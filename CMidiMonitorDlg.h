#pragma once
// CMidiMonitorDlg : FM/MIDI モニタのホスト窓（XG/GS MIDI 描画はこのクラス）。
// FM 表示は子 CFmMonitorDlg。同時再生は無いので中身は完全に切り替える。
#include "afxdialogex.h"
#include "CCustomControl.h"
#include "GdiSoft3D.h"
#include "gpu/GpuDx11.h"
#include "CMidiHwPanel.h"
#include "UiTickPump.h"

class CFmMonitorDlg;

class CMidiMonitorDlg : public CCustomBlurDialogExBase
{
	DECLARE_DYNAMIC(CMidiMonitorDlg)

public:
	CMidiMonitorDlg(CWnd* pParent = nullptr);
	virtual ~CMidiMonitorDlg();

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_MIDIMONITOR };
#endif

	static constexpr int PART_MAX = 32;
	static constexpr int NOTE_MAX = 128;
	static constexpr int NAME_CHARS = 24;
	static constexpr int EV_MAX = 500000;

	struct MmEv {
		unsigned __int64 tick; // SMF tick
		__int64 sample;        // 再生サンプル位置（テンポ変化込み）
		DWORD msg;             // ショート、または 0xff テンポ / 0xf0 SysEx / 0xfe 拍子 / 0xfd 調
		DWORD aux;             // テンポ usec、SysEx 長、拍子パックなど
		int port;              // 0=A 1=B（FF 21）
		int sysexOff;          // m_sx へのオフセット。SysEx でなければ -1
	};

	void PumpSyncNow(); // 自前 60Hz tick。同期は毎ティック、描画は Invalidate
	void IdlePulse();   // OnIdle / タイマ2。CPU 余裕があるときだけ PumpIdle
	void ResetPlaybackState(); /* 再生停止・曲切替でパートとカーソルを初期化 */
	void DetachForDestroy();
	void PaletteApplySoft3D();
	void PersistSoft3D();
	void LayoutHelpBtn();
	void ShowHelpSheet();
	GdiSoft3D::Cam m_cam;
	void ApplyMapForce(int force); /* GS/XG マップ強制 */
	void ReloadCurrentMidi();
	const wchar_t* LoadedMidiPath() const { return m_loadedPath; }
	const wchar_t* LoadedSourcePath() const { return m_sourcePath; }
	int IsFmView() const { return m_fmView; }
	void SyncFmMidiView();
	void ApplyPcAudioKeys(const BYTE levels108[108]); /* 無演奏時のPC音鍵盤 */

protected:
	virtual void DoDataExchange(CDataExchange* pDX);
	virtual BOOL OnInitDialog();
	DECLARE_MESSAGE_MAP()

	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnMove(int x, int y);
	afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);
	afx_msg void OnClose();
	afx_msg void OnDestroy();
	afx_msg void OnBnClickedHelp();
	afx_msg void OnContextMenu(CWnd* pWnd, CPoint point);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg BOOL OnTtnNeedText(UINT id, NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg LRESULT OnUiTick(WPARAM wParam, LPARAM lParam);
	virtual BOOL PreTranslateMessage(MSG* pMsg);

private:
	struct Part {
		int pc;         // プログラム 0..127
		int bankMsb;    // CC0
		int bankLsb;    // CC32（GS マップ）
		int mapId;      // 表示用マップ（55/88/XG など）
		int vol;        // CC7
		int exp;        // CC11
		int pan;        // CC10
		int rev;        // CC91
		int crs;        // CC93
		int var;        // CC94
		int dt;         // デチューン
		int vibRat;
		int vibDpt;
		int vibDly;
		int lpf;
		int rsn;
		int hpf;
		int atk;
		int dcy;
		int rls;
		int eqLow;
		int eqHigh;
		int nrpnMsb;
		int nrpnLsb;
		int rpnMsb;
		int rpnLsb;
		int dataMsb;
		BYTE noteOn[NOTE_MAX];    // ベロシティ。0=オフ
		BYTE noteFlash[NOTE_MAX]; // Note On で 48。TickVisuals が ms 減算。短い音でも鍵盤が点く
		int lastNote;
		int lastVel;
		int sus;        // CC64 Hold
		int isDrum;
		int drumMap;    // GS USE FOR RHYTHM。0=OFF 1=MAP1 2=MAP2。同じ番号は同じキット
		BYTE xgPartMode; // XG 08 pp 06。0=Normal 1+=Drum（MSB127 と OR）
		int held;       // 押鍵数。メータはフェードさせない（glow は使わない）
		int rxCh;   // 0-15, 16=off（GS Rx Channel）
		int rxPort; // 0=A 1=B 2=both
		float lev;
		BYTE glowVol;   // 旧: メータ発光。いまは 0 のまま（バーをフェードさせない）
		BYTE glowExp;
		BYTE glowPan;
		BYTE glowRev;
		BYTE glowCrs;
		BYTE glowVar;
		BYTE fadeCh;
		BYTE fadeInst;
		BYTE fadeVib;
		BYTE fadeFilt;
		BYTE fadeEnv;
		BYTE fadeEq;
		BYTE fadeNrpn;
		BYTE heard;     // このパートにイベントが来た
		BYTE efxOn;
		BYTE insMark;
		wchar_t name[NAME_CHARS];
	};

	Part m_show[PART_MAX];
	int m_showBpm, m_showTpc, m_showNotes, m_showPeak, m_showVol, m_showSys;
	int m_showRev, m_showCho, m_showVar, m_showVarPacked, m_showVarConn, m_showIns1, m_showIns2, m_showDrum;
	int m_showIns3, m_showIns4, m_showDly;
	int m_showRevPacked, m_showChoPacked;
	int m_showDiv, m_showTsN, m_showTsD, m_showTransp, m_showKeySf, m_showKeyMin, m_showFrozen;
	int m_showBar, m_showBars, m_showBeat, m_showTick, m_showTpm, m_showNum;
	int m_showHeard, m_showHold, m_showMapKind, m_showCh32, m_showSmfFmt, m_showSmfTr, m_showEvN, m_showSr;
	int m_showLiveKind;
	wchar_t m_showTitle[280];
	wchar_t m_showCopy[280];
	wchar_t m_showLive[280];

	void ReleasePaintBuffers();
	bool EnsureFrameBuffer(CDC& refDC, int w, int h);
	void DrawMonitor2D(CDC& dc, int w, int h, UINT dpi);
	void DrawMonitor3D(CDC& dc, int w, int h);
	void DrawMiniKeys(CDC& dc, const CRect& rc, const Part& p, COLORREF keyW, COLORREF keyB);
	int TryGpuFrame(HDC hdcDest, int w, int h, int capH, UINT dpi);
	void DrawVBar(CDC& dc, int x, int y, int bw, int bh, int v0, int vmax, COLORREF col, int glow, int idle);
	void DrawPanBar(CDC& dc, int x, int y, int bw, int bh, int pan, int glow, int idle);
	void DrawHeader(CDC& dc, int w, int headH, UINT dpi);
	void FillLcdSnap(MidiHwLcdPartSnap out[16], BYTE keyBits[16], int bank) const;
	int LcdHeardHi() const;
	void DrawInsFoot(CDC& dc, int y, int w, int footH, UINT dpi);
	void DrawPartRow(CDC& dc, int i, int y, int rowH, int w, UINT dpi, int forceKeys);
	void BuildInsLine(int slot, wchar_t* out, int outN);
	void SyncXgInsParts();
	int PartHasInsertion(int i) const;
	void TickVisuals();
	void TickNotePeak();
	void UpdateNoteMeter();
	void PollAppVolume();
	void InvalidateDirty();
	int AppVolPercent() const;
	void SetAppVolPercent(int pct);
	bool HitVolBar(CPoint clientPt) const;
	int HitMonitor(CPoint clientPt, int& part, CRect& cell) const;
	int KeyAt(const CRect& rc, CPoint pt) const;
	void InjectShort(int part, DWORD msg);
	void DrainLiveTap();       // VST ホスト鍵盤／ハード MIDI をモニタへ
	void SnapshotLiveNotes();
	void MarkHostOccupiedParts();
	void LatchPart(int part, BYTE bit);
	bool IsLatched(int part, BYTE bit) const;
	void ApplyDragValue(CPoint clientPt);
	void ReleasePlayNote();
	void SyncFromPlayback();
	void UpdatePlayPos();
	void ApplyDueEvents(int lastDue); // playb までに届いた SMF イベント
	void LoadCurrentMidi();           // 再生中パスの SMF をパース。起動時は呼ばない
	void UnloadMidi();
	void ResetParts();
	void ApplyModeFxDefaults(); // GS/XG リセット後の Reverb/Chorus/Delay
	void CaptureFxKeep(); // INSERTION/EFX/送りは ResetParts と別コピー
	void RestoreFxKeep();
	void InitPartDefaults(int i, BYTE heard);
	void ResetPartsBank(int port);
	void ApplyEvent(const MmEv& e);
	void ApplyShort(int port, DWORD msg, BOOL fromUser = FALSE, BOOL liveExact = FALSE);
	void ApplySysex(const BYTE* d, int n, int livePort = -1);
	void ApplyNrpn(Part& p);
	void ApplyXgPartByte(int part, int addr, BYTE v);
	void ApplyGsPartByte(Part& p, int kind, int addr, BYTE v, int* changed, int* mark);
	void CaptureDrumKit(int map, const Part& s);
	void ShareDrumKit(int map);
	void RefreshPartName(Part& p);
	void LookupToneName(int isXg, int mapId, int bankMsb, int bankLsb, int pc, int isDrum, wchar_t* out, int outN);
	void PersistPos();
	void PumpIdle(); // 同期＋ライブタップ＋TickVisuals＋InvalidateDirty。描画はしない
	void ExtrapolateHeard(__int64& pbHeard); // playy==0 は補間しない。上限は sr/40（約 25ms）
	void SyncSoft3DFromSave();
	bool IsView3D() const { return m_viewMode == 1; }
	int Scale(int v96, UINT dpi) const { return MulDiv(v96, (int)dpi, 96); }
	int LayPartY(int i) const;
	int LayPartH(int i) const;
	int LayFootY() const { return LayPartY(PART_MAX); }
	UINT WindowDpi() const;

	CCustomStandardButton m_help;
	CToolTipCtrl m_tooltip;
	TCHAR m_hoverTip[256];

	CDC m_frameDC;
	CBitmap m_frameBmp;
	CBitmap* m_frameOld;
	int m_frameW;
	int m_frameH;
#if CCUSTOM_AERO_SUPPORT
	CCC_ChromaBlitCache m_chromaCache;
	int m_chromaW;
	int m_chromaH;
	bool m_chromaReady;
#endif
	GpuMonSurf m_gpu;

	CFont m_fontHead;
	CFont m_fontCell;
	CFont m_fontTiny;
	int m_fontDpi;
	int m_fontH;

	Part m_part[PART_MAX];
	MmEv* m_ev;          // EV_MAX まで。malloc。Load 失敗時 NULL
	int m_evCount;
	int m_evPos;         // ApplyDueEvents が次に読む位置
	int m_hadNote;
	__int64 m_hearPlayb;
	__int64 m_barPlayb; /* 小節表示用。出力位置。イベントが無くても止めない */
	BYTE* m_sx;          // SysEx プール
	int m_sxBytes;
	int m_division;
	int m_sampleRate;
	__int64 m_loopStartSample;
	__int64 m_loopEndSample;
	int m_loopRewindPend; /* J を検知済み。可聴位置が Q に届いてからノートを描き直す */
	__int64 m_lastPlayb;
	LONG m_playGen; /* play() 世代。同じ .mid の再演奏で SMF を読み直す */
	wchar_t m_loadedPath[520];
	wchar_t m_sourcePath[520];
	wchar_t m_titleBuf[280];
	wchar_t m_copyBuf[280];
	wchar_t m_liveText[280];
	wchar_t m_lyricHold[280]; // FF 05。マーカーが来ても消さない
	wchar_t m_markerText[280];
	int m_liveTextKind; // 0=なし 1=Text 5=Lyric 6=Marker 7=Cue
	int m_smfFormat;
	int m_smfTracks;
	int m_gsMapKind; // 0=なし 1=55 2=88 3=88Pro 4=8820 5=GM 6=SD 8=LA 9..=ETC（CC32 / 音色マップ）
	int m_gsModuleKind; // LCD 機種。00 00 7F の System Mode。CC32 の 55MAP では変えない
	int m_fileHasXg;
	int m_fileHasGm;
	int m_fileHasSd;
	int m_gs32;      // GS Port B / XG 17-32 SysEx
	int m_kitPc[3];    // MAP1/MAP2 のドラムセット。0 は未使用
	int m_kitMsb[3];
	int m_kitLsb[3];
	int m_kitMapId[3];
	int m_kitOn[3];    // その番号へ PC が来た。1 になるまで初期キットは STANDARD 1
	int m_mirrorToB; // FF 21 無し: チャンネル MIDI が両ケーブルに届く
	struct MmTsEv {
		unsigned __int64 tick;
		int num;
		int den;
	};
	MmTsEv m_tsEv[64];
	int m_tsEvN;
	unsigned __int64 m_maxTick;
	int m_posBar, m_posBars, m_posBeat, m_posTick, m_posTpm, m_posNum;

	int m_usecQn;
	int m_tsNum;
	int m_tsDen;
	int m_keySf;
	int m_keyMin;
	int m_transpose;
	int m_sysMode; // 0=GM 1=GS 2=XG
	int m_revType;
	int m_choType;
	int m_varType;
	int m_revPacked;
	int m_choPacked;
	int m_varPacked; // XG variation TYPE (MSB<<8)|LSB; 0 until SysEx
	int m_varConn;   // XG 02 01 5A: 0=INSERTION, 1=SYSTEM
	int m_ins1;      // XG TYPE (MSB<<8)|LSB, or GS EFX (MSB<<8)|LSB
	int m_ins2;
	int m_ins3;      // XG Insertion 3 (MU2000 等 03 02)
	int m_ins4;      // XG Insertion 4 (03 03)
	int m_dlyType;   // GS Delay Macro 40 01 50（ヘッダ Variation 列）
	BYTE m_gsEfx[32];
	BYTE m_gsEfxHasLsb;
	DWORD m_gsEfxMask;
	BYTE m_insBlk[4][48];
	BYTE m_varBlk[32];
	int m_noteCount;
	int m_masterVol;
	float m_notesPeak;
	int m_notesPeakHold; // ピーク据え置き残り。90 ティック≒1.4s（16ms 基準）。落ちは 0.07/tick
	int m_layW;
	int m_dragKind;
	int m_dragPart;
	int m_playPart;
	int m_playNote;
	DWORD m_latchUntil[PART_MAX];
	BYTE m_latchMask[PART_MAX];

	int m_viewMode;
	int m_mapForce;
	bool m_frozen;
	bool m_alwaysOnTop;
	bool m_paintDisabled;
	UiTickPump m_tickPump;
	bool m_rotDragging;
	CPoint m_rotDragOrigin;
	float m_rotDragYaw0;
	float m_rotDragPitch0;
	DWORD m_soft3dTourUntil;
	int m_hoverCol;
	int m_hoverPart;
	int m_layHeadH;
	int m_layRowH;
	int m_layFootH;
	int m_layExtra;
	int m_persistAge;
	int m_visAcc;        // 発光・lev 減衰の余り ms。16ms 単位で最大 4 ステップ
	DWORD m_visLastMs;
	__int64 m_pbAnchor;  // ExtrapolateHeard: 前回の pbHeard。同じ値なら QPC で補間
	LONGLONG m_pbQpc;
	LONGLONG m_pbFreq;
	LONGLONG m_idleLastQpc; // IdlePulse の最短間隔（前面 4ms / 裏 16ms）
	int m_drumGlow;
	int m_dispBpm;
	DWORD m_dirtyRows;
	DWORD m_rowLive;
	DWORD m_nameNeed;
	int m_burstApply;
	int m_fxKeepPend; // Seek(0)/再読込のあと、頭の GM/XG が消す前の FX を戻す
	CFmMonitorDlg* m_fm;
	int m_fmView;
	BYTE m_pcAudioOn[NOTE_MAX];
	void EnsureFmChild();
	void LayoutFmChild();
	void HideMidiGpuOverlay();
	int FmShowing() const;
	bool m_dirtyHead;
	bool m_fullDraw;
	bool m_volDragging;
	CRect m_volBarRc;
	CRect m_notesBarRc;
	CRect m_lcdRc;
	MidiHwLcdState m_lcd;
	int m_lcdSelA;
	int m_lcdSelB;
	int m_lcdUser; // 0=A01 … クリックの ◀▶ でだけ動かす
	CRect m_lcdPrevRc;
	CRect m_lcdNextRc;
	BYTE m_showLcdSeg[PART_MAX];
	int m_showLcdMode;
	int m_showLcdSelA;
	int m_showLcdSelB;
	int m_showLcdKind;
	int m_showLcdPage;
	int m_showLcdScroll;
	unsigned m_showLcdGen;
	wchar_t m_plugShown[PART_MAX][40];
	wchar_t m_insLine[4][220];
	wchar_t m_showInsLine[4][220];
	int InsFootCount() const;
	int InsPacked(int slot) const;
};

/* SMF の FF 05 を百秒単位で返す。歌詞が無ければ 0。先頭は "..."、末尾は番兵 */
int MidiSmfFillLrc(const wchar_t* path, CString* lines, DWORD* cs, int cap);
