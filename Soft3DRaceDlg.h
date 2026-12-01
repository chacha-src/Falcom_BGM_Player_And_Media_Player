#pragma once
#include "afxwin.h"
#include "CCustomControl.h"
#include "resource.h"
#include <d3d11.h>
#include <dxgi.h>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;
struct ID3D11RenderTargetView;
struct ID3D11DepthStencilView;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;
struct ID3D11UnorderedAccessView;
struct ID3D11VertexShader;
struct ID3D11HullShader;
struct ID3D11DomainShader;
struct ID3D11PixelShader;
struct ID3D11ComputeShader;
struct ID3D11InputLayout;
struct ID3D11Buffer;
struct ID3D11SamplerState;
struct ID3D11RasterizerState;
struct ID3D11DepthStencilState;
struct ID3D11BlendState;

class CS3rView : public CCustomStatic
{
	DECLARE_DYNAMIC(CS3rView)
public:
	CS3rView();
	virtual ~CS3rView();
	void RequestRedraw() {}
	BOOL InitDx();
	void ReleaseDx();
	void ClearTerrMesh();
	void ClearStaticMeshes();
	BOOL UploadDefaultVB(ID3D11Buffer** dst, UINT* nOut, const void* verts, UINT nVerts, UINT stride = 0);
	BOOL PushDefaultVBPart(ID3D11Buffer** arr, UINT* nArr, int& parts, const void* verts, UINT nVerts);
	BOOL UploadDefaultIB(ID3D11Buffer** dst, UINT* nOut, const UINT* idx, UINT nIdx);
	BOOL ResizeDx(int w, int h);
	BOOL ResizeDxCore(int w, int h);
	void ApplyPendingResize();
	DWORD m_presentStall;
	int m_dxFailStage; // InitDx 失敗段階（デバッグ用）
	HRESULT m_dxFailHr;
	BOOL EnsureSceneTargets(int w, int h);
	void PresentFrame();
	void NoteContextLost(HRESULT hr);
	BOOL m_ready;
	UINT m_scFlags;
	int m_vw, m_vh;
	volatile LONG m_wantW, m_wantH;

	ID3D11Device* m_dev;
	ID3D11DeviceContext* m_imm;
	IDXGISwapChain* m_swap;
	ID3D11RenderTargetView* m_bbRtv;
	ID3D11Texture2D* m_dsTex;
	ID3D11DepthStencilView* m_dsv;
	ID3D11ShaderResourceView* m_dsSrv;
	ID3D11Texture2D* m_sceneTex;
	ID3D11RenderTargetView* m_sceneRtv;
	ID3D11ShaderResourceView* m_sceneSrv;
	ID3D11Texture2D* m_postTex;
	ID3D11RenderTargetView* m_postRtv;
	ID3D11ShaderResourceView* m_postSrv;
	ID3D11Texture2D* m_shadowTex;
	ID3D11DepthStencilView* m_shadowDsv;
	ID3D11ShaderResourceView* m_shadowSrv;
	int m_shadowSize; /* runtime; 0=off */
	// バックミラー／水面反射用の小RT（0=無効）
	int m_rearW, m_rearH, m_reflectSize;
	ID3D11Texture2D* m_rearTex;
	ID3D11RenderTargetView* m_rearRtv;
	ID3D11ShaderResourceView* m_srvRear;
	ID3D11Texture2D* m_rearDs;
	ID3D11DepthStencilView* m_rearDsv;
	ID3D11Texture2D* m_reflectTex;
	ID3D11RenderTargetView* m_reflectRtv;
	ID3D11ShaderResourceView* m_srvReflect;
	ID3D11Texture2D* m_reflectDs;
	ID3D11DepthStencilView* m_reflectDsv;
	BOOL EnsureAuxTargets();
	BOOL EnsureShadowTarget(int wantSize);
	void ReleaseAuxTargets();
	float m_casStrength;
	int m_gfxSsr; /* 0/1/2 */
	int m_gfxDof; /* 0/1/2 */
	int m_aniso;

	ID3D11VertexShader* m_vsTess;
	ID3D11HullShader* m_hsTess;
	ID3D11DomainShader* m_dsTess;
	ID3D11GeometryShader* m_gsWind; // 情景の風揺れ（テッセ後／ソリッド）
	ID3D11PixelShader* m_psBand;
	ID3D11VertexShader* m_vsSolid;
	ID3D11VertexShader* m_vsWater; // 水面ウェーブ変位
	ID3D11VertexShader* m_vsInst; // 機体・障害の GPU インスタンス
	ID3D11PixelShader* m_psSolid;
	ID3D11PixelShader* m_psCloud; // 雲カード専用（影・fbmなし）
	ID3D11PixelShader* m_psWater; // 水面＋平面反射（反射RT無しでもcubemap）
	ID3D11PixelShader* m_psTerr; // 地形専用（傾斜・河川・テーマ着色）
	ID3D11PixelShader* m_psCraft; // 機体専用（キャラテクスチャ）
	ID3D11VertexShader* m_vsHud;
	ID3D11PixelShader* m_psHud;
	ID3D11PixelShader* m_psHudLine;
	ID3D11VertexShader* m_vsPost;
	ID3D11PixelShader* m_psSsr;
	ID3D11PixelShader* m_psDof;
	ID3D11PixelShader* m_psFinal;
	ID3D11ComputeShader* m_csNoise;
	ID3D11ComputeShader* m_csGridCount;
	ID3D11ComputeShader* m_csGridWrite;
	ID3D11Buffer* m_vbTerrGpu;
	ID3D11UnorderedAccessView* m_uavTerrGpu;
	ID3D11Buffer* m_vbWaterGpu;
	ID3D11UnorderedAccessView* m_uavWaterGpu;
	ID3D11Buffer* m_hmBuf[3];
	ID3D11ShaderResourceView* m_hmSrv[3];
	ID3D11Buffer* m_gridCB;
	ID3D11Buffer* m_gridCnt;
	ID3D11UnorderedAccessView* m_uavGridCnt;
	ID3D11Buffer* m_gridCntStage;
	ID3D11Buffer* m_gridBase;
	ID3D11ShaderResourceView* m_srvGridBase;
	UINT m_gpuTerrVerts;
	UINT m_gpuWaterVerts;
	int m_gpuTerrOn;
	int m_gpuWaterOn;
	ID3D11InputLayout* m_ilPatch;
	ID3D11InputLayout* m_ilSolid;
	ID3D11InputLayout* m_ilInst;
	ID3D11InputLayout* m_ilHud;

	ID3D11Buffer* m_cbFrame;
	ID3D11Buffer* m_cbSkin; // GPU スキニング骨行列 16 本
	ID3D11Buffer* m_vbDyn;
	enum { S3R_MESH_PARTS = 4096 };
	ID3D11Buffer* m_vbTerr[S3R_MESH_PARTS];
	ID3D11Buffer* m_vbBand[S3R_MESH_PARTS];
	ID3D11Buffer* m_vbWater[S3R_MESH_PARTS];
	ID3D11Buffer* m_vbScenery[S3R_MESH_PARTS];
	int m_vbTerrParts, m_vbBandParts, m_vbWaterParts, m_vbSceneryParts;
	ID3D11Buffer* m_vbObs;
	ID3D11Buffer* m_ibObs;
	ID3D11Buffer* m_vbObsInst;
	ID3D11Buffer* m_vbCraft;
	ID3D11Buffer* m_ibCraft;
	ID3D11Buffer* m_vbCraftInst; // DYNAMIC、毎フレーム 12 機分だけ
	ID3D11Buffer* m_vbHud;
	UINT m_vbDynBytes;
	UINT m_vbHudBytes;
	UINT m_vbTerrN[S3R_MESH_PARTS];
	UINT m_vbBandN[S3R_MESH_PARTS];
	UINT m_vbWaterN[S3R_MESH_PARTS];
	UINT m_vbSceneryN[S3R_MESH_PARTS];
	UINT m_obsNvGpu, m_obsNiGpu, m_obsInstN;
	UINT m_craftNvGpu, m_craftNiGpu;
	BYTE* m_cpuDynScratch;
	UINT m_cpuDynScratchBytes;
	BYTE* m_cpuHudScratch;
	UINT m_cpuHudScratchBytes;
	BYTE* m_cpuBakeScratch;
	UINT m_cpuBakeScratchBytes;

	enum { S3R_THEME_N = 8 };
	ID3D11Texture2D* m_texTheme[S3R_THEME_N];
	ID3D11ShaderResourceView* m_srvTheme[S3R_THEME_N];
	ID3D11Texture2D* m_texThemeD[S3R_THEME_N];
	ID3D11ShaderResourceView* m_srvThemeD[S3R_THEME_N];
	ID3D11Texture2D* m_texCraft;
	ID3D11ShaderResourceView* m_srvCraft;
	ID3D11Texture2D* m_texCraftD;
	ID3D11ShaderResourceView* m_srvCraftD;
	ID3D11Texture2D* m_texBand;
	ID3D11ShaderResourceView* m_srvBand;
	ID3D11Texture2D* m_texWater;
	ID3D11ShaderResourceView* m_srvWater;
	ID3D11Texture2D* m_texWaterD;
	ID3D11ShaderResourceView* m_srvWaterD;
	ID3D11Texture2D* m_texObs;
	ID3D11ShaderResourceView* m_srvObs;
	ID3D11Texture2D* m_texObsD;
	ID3D11ShaderResourceView* m_srvObsD;
	ID3D11Texture2D* m_texEnv;
	ID3D11ShaderResourceView* m_srvEnv;
	ID3D11Texture2D* m_texEnv2;
	ID3D11ShaderResourceView* m_srvEnv2;
	ID3D11Texture2D* m_texSky;
	ID3D11ShaderResourceView* m_srvSky;
	ID3D11Texture2D* m_texSky2;
	ID3D11ShaderResourceView* m_srvSky2;
	ID3D11Texture2D* m_texSky3;
	ID3D11ShaderResourceView* m_srvSky3;
	ID3D11Texture2D* m_texSky4;
	ID3D11ShaderResourceView* m_srvSky4;
	ID3D11Texture2D* m_texItem;
	ID3D11ShaderResourceView* m_srvItem;
	ID3D11Texture2D* m_texWood;
	ID3D11ShaderResourceView* m_srvWood;
	ID3D11Texture2D* m_texWoodN;
	ID3D11ShaderResourceView* m_srvWoodN;
	ID3D11Texture2D* m_texNoise;
	ID3D11ShaderResourceView* m_srvNoise;
	ID3D11UnorderedAccessView* m_uavNoise;
	ID3D11Texture2D* m_texClear;
	ID3D11ShaderResourceView* m_srvClear;
	int m_clearTexW, m_clearTexH;
	ID3D11Texture2D* m_texHud;
	ID3D11ShaderResourceView* m_srvHud;
	int m_hudTexW, m_hudTexH;
	ID3D11Texture2D* m_texGauge;
	ID3D11ShaderResourceView* m_srvGauge;
	int m_gaugeTexW, m_gaugeTexH;
	ID3D11Texture2D* m_texStand;
	ID3D11ShaderResourceView* m_srvStand;
	int m_standTexW, m_standTexH;
	ID3D11Texture2D* m_texBubble;
	ID3D11ShaderResourceView* m_srvBubble;
	int m_bubbleTexW, m_bubbleTexH;
	enum { S3R_BUBBLE_MAX = 12, S3R_ITEMLAB_MAX = 13 };
	float m_bubbleU0[S3R_BUBBLE_MAX], m_bubbleV0[S3R_BUBBLE_MAX];
	float m_bubbleU1[S3R_BUBBLE_MAX], m_bubbleV1[S3R_BUBBLE_MAX];
	int m_bubbleN;
	ID3D11Texture2D* m_texItemLab;
	ID3D11ShaderResourceView* m_srvItemLab;
	float m_itemLabU0[S3R_ITEMLAB_MAX], m_itemLabV0[S3R_ITEMLAB_MAX];
	float m_itemLabU1[S3R_ITEMLAB_MAX], m_itemLabV1[S3R_ITEMLAB_MAX];
	int m_itemLabN;

	ID3D11SamplerState* m_sampLin;
	ID3D11SamplerState* m_sampAniso;
	ID3D11SamplerState* m_sampPoint;
	ID3D11SamplerState* m_sampCmp;
	ID3D11RasterizerState* m_rsSolid;
	ID3D11RasterizerState* m_rsShadow;
	ID3D11RasterizerState* m_rsNoCull;
	ID3D11DepthStencilState* m_dssWrite;
	ID3D11DepthStencilState* m_dssRead;
	ID3D11DepthStencilState* m_dssOff;
	ID3D11BlendState* m_bsOpaque;
	ID3D11BlendState* m_bsAlpha;
	ID3D11BlendState* m_bsAdd;

	BOOL CreateShaders();
	BOOL CreateProcTextures();
	BOOL BakeNoiseCS();
	BOOL DispatchHeightGrid(int water, int gN, float x0, float z0, float step,
		const float* hm, const float* hmRaw, const float* hmPath,
		float hmX0, float hmZ0, float hmStep,
		float cr, float cg, float cb, float refineR, float tunR, float axis,
		float wy, float depthRef, float wr, float wg, float wb);
	BOOL BakeClearTexture(const wchar_t* text, float alpha);
	void ReleaseClearTexture();
	BOOL BakeHudTexture(const wchar_t* text);
	void ReleaseHudTexture();
	BOOL BakeGaugeTexture(float kmh, float rpm01);
	void ReleaseGaugeTexture();
	struct S3rStandRow {
		wchar_t name[16];
		int rank;
		int isPlayer;
		float cr, cg, cb;
		int lapShowN;
		int lapNo[4];
		float lapSec[4];
		int retired;
	};
	BOOL BakeStandingsTexture(const S3rStandRow* rows, int nRows, int nitroStock, int nitroMax, float nitroPulse);
	void ReleaseStandingsTexture();
	struct S3rBubbleRow {
		wchar_t text[40];
		int isPlayer;
	};
	BOOL BakeBubbleTexture(const S3rBubbleRow* rows, int nRows);
	void ReleaseBubbleTexture();
	BOOL BakeItemLabTexture(const wchar_t* const* labels, int nLabels);
	void ReleaseItemLabTexture();

protected:
	afx_msg void OnPaint();
	afx_msg LRESULT OnPrintClient(WPARAM, LPARAM);
	afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
	afx_msg void OnSize(UINT, int, int);
	afx_msg void OnDestroy();
	afx_msg void OnContextMenu(CWnd*, CPoint);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnRButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg void OnMButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnMButtonUp(UINT nFlags, CPoint point);
	afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
	DECLARE_MESSAGE_MAP()
};

class CSoft3DRaceDlg : public CCustomBlurDialogBase
{
	DECLARE_DYNAMIC(CSoft3DRaceDlg)
public:
	CSoft3DRaceDlg(CWnd* p = NULL);
	virtual ~CSoft3DRaceDlg();
	enum { IDD = IDD_SOFT3DRACE };
	enum {
		S3R_MAX_CRAFT = 12,
		S3R_NITRO_MAX = 5,
		S3R_BLAST_N = 72,
		S3R_FX_N = 240,
		FX_SPARK = 0,
		FX_SMOKE = 1,
		FX_DUST = 2,
		FX_PICK = 3,
		FX_EMBER = 4,
		S3R_MAX_OBS = 640,
		S3R_MAX_ITEMS = 64,
		S3R_SPLINE_MAX = 96,
		S3R_PATH_SAMPLES = 1024,
		S3R_CRAFT_VMAX = 262144,
		S3R_CRAFT_IMAX = 1048576,
		S3R_OBS_VMAX = 32768,
		S3R_OBS_IMAX = 98304,
		S3R_HM_N = 161,
		S3R_CARVE_MAX = 128,
		ITEM_TEMPO = 1,
		ITEM_PITCH_UP = 2,
		ITEM_PITCH_DN = 4,
		ITEM_NEXT = 8,
		ITEM_EQ = 16,
		ITEM_WINDOW = 32,
		ITEM_TEMPO_DN = 64,
		ITEM_PREV = 128,
		ITEM_VOL_UP = 256,
		ITEM_VOL_DN = 512,
		ITEM_REVERB = 1024,
		ITEM_XFADE = 2048,
		ITEM_EQ_FLAT = 4096,
		ITEM_RANDOM = 8192,
		ITEM_ALL = 16383,
		KIND_TEMPO = 1,
		KIND_TEMPO_DN = 2,
		KIND_PITCH_UP = 3,
		KIND_PITCH_DN = 4,
		KIND_NEXT = 5,
		KIND_PREV = 6,
		KIND_VOL_UP = 7,
		KIND_VOL_DN = 8,
		KIND_EQ = 9,
		KIND_EQ_FLAT = 10,
		KIND_REVERB = 11,
		KIND_XFADE = 12,
		KIND_RANDOM = 13,
		PHASE_IDLE = 0,
		PHASE_COUNTDOWN = 1,
		PHASE_RACE = 2,
		PHASE_FINISH = 3,
		PHASE_PODIUM = 4,
		PHASE_DEMO = 5, // 生成〜スタート前：全体俯瞰＋全機AIデモ
		AI_SUPER_EASY = 0, // 超簡単（旧・普通相当のゆるさ）
		AI_EASY = 1,
		AI_NORMAL = 2,
		AI_HARD = 3,
		AI_FEROCIOUS = 4, // 強烈
		AI_COUNT = 5,
		LEN_AUTO = 0,
		LEN_SHORT = 1,
		LEN_NORMAL = 2,
		LEN_LONG = 3,
		THEME_AUTO = 0,
		THEME_FOREST = 1,
		THEME_RUINS = 2,
		THEME_OIL = 3,
		THEME_NIGHT = 4,
		THEME_UNDER = 5,
		THEME_GRASS = 6,
		THEME_MESA = 7,
		THEME_CLOUD = 8,
		THEME_COUNT = 8
	};

protected:
	virtual void DoDataExchange(CDataExchange*);
	virtual BOOL PreTranslateMessage(MSG*);
	virtual void PostNcDestroy();
	DECLARE_MESSAGE_MAP()
	void LayoutHelpBtn();
	void LayoutAll();
	void PumpQueued(BOOL input);
	void PersistUi();
	void PersistWindowRect();
	void ApplySavedWindowRect();
	CFont m_uiFont;

	int ReadAiFromUi();
	void SetAiToUi(int v);
	int ReadOppFromUi();
	void SetOppToUi(int v);
	int ReadLenFromUi();
	void SetLenToUi(int v);
	int ReadLapsFromUi();
	void SetLapsToUi(int v);
	int ReadThemeFromUi();
	void SetThemeToUi(int v);
	int ReadInvertFromUi();
	void SetInvertToUi(int v);
	int ReadMeshFromUi();
	void SetMeshToUi(int v);
	int ReadGfxFromUi();
	void SetGfxToUi(int v);

	void GenerateCourse();
	void GenerateCourseWithSeed(DWORD seed);
	void BuildCraftMeshes();
	void BuildObstacleMesh(int theme);
	void PlaceObstaclesAndItems();
	void ResetRaceState();
	void BeginDemoPreview();
	void StartRace();
	void TickPhysics(float dt);
	void TickAi(float dt);
	void TickItems(float dt);
	void TickCountdown(float dt);
	void TickPodium(float dt);
	void TickDemo(float dt);
	BOOL AllAliveFinished() const;
	void EnterPodium();
	float AiPaceIndep(float sk) const;
	void AiCapPair(float sk, float raceCap, float pace, float plNow, float indep, int demo, int finishRush, float& softFloor, float& hardCap) const;
	void UpdateRanks();
	void ApplyItem(int kind);
	void TryPickupCraft(int ci);
	void CaptureAudioBaseline();
	void RestoreAudioBaseline();
	void UpdateStatus();
	void ShowHelpSheet();
	void ShowContextMenu(CPoint screenPt);
	void BakeStaticMeshes();
	void RenderScene();
	void EnsureHudBake();
	void EnsureGaugeBake();
	void EnsureStandingsBake();

	void SplinePoint(float t, float& x, float& y, float& z) const;
	void SplineTangent(float t, float& x, float& y, float& z) const;
	void SplineFrame(float t, float& px, float& py, float& pz, float& tx, float& ty, float& tz, float& nx, float& ny, float& nz, float& bx, float& by, float& bz) const;
	float ClosestSplineT(float x, float y, float z, float hintT) const;
	// 速度に応じて pathT の前進を制限（円周コースでの誤ラップ防止）
	float AdvancePathT(float x, float y, float z, float prevT, float spd, float dt) const;
	float DistToBand(float x, float y, float z, float t, float& outCx, float& outCy, float& outCz) const;
	// 帯ローカル座標（lat=binormal, vert=normal）。見た目のリボン判定用
	void BandLocal(float x, float y, float z, float t, float& lat, float& vert, float& cx, float& cy, float& cz) const;
	float BandHalfWidth() const;
	float SpeedScale() const;
	float RaceSpeedCap(int boosted=0) const; // 物理上限（表示は SpeedToKmh で×20）
	float SpeedToKmh(float vx, float vy, float vz) const;
	float BandSpeedFactor(float lat, float vert) const; // 帯横軸中央=最大、上下オフセットで減速
	float PathArcBetween(float t0, float t1) const;
	float GroundY(float x, float z) const;
	float RawGroundY(float x, float z) const;
	float EffectiveLaps() const;
	float CourseScale() const;
	int EffectiveTheme() const;
	int ItemMask() const;

public:
	BOOL HandleAccelMessage(MSG* pMsg);
	void TickFrame();
	void InputAccel(BOOL on) { m_accelHeld = on ? 1 : 0; }
	void InputBrake(BOOL on) { m_brakeHeld = on ? 1 : 0; }
	void InputLookback(BOOL on) {
		const int want = on ? 1 : 0;
		if (want != m_lookback) m_camSmoothInit = 0; // トンネル補間を即座に切り替える
		m_lookback = want;
	}
	void InputSteerDelta(float dyaw, float dpitch); // マウス: 自機の向き
	void InputCameraDelta(float dyaw, float dpitch); // パッド右スティック等: 追従カメラオフセット
	void InputZoom(int dir);
	virtual BOOL OnInitDialog();
	virtual void OnOK() {}
	virtual void OnCancel() { RequestDestroyWindow(); }
	void RequestDestroyWindow();
	afx_msg void OnStart();
	afx_msg void OnGen();
	afx_msg void OnClose();
	afx_msg void OnCloseBtn();
	afx_msg void OnHelp();
	afx_msg void OnAiChanged();
	afx_msg void OnOppChanged();
	afx_msg void OnLenChanged();
	afx_msg void OnLapsChanged();
	afx_msg void OnThemeChanged();
	afx_msg void OnInvertChanged();
	afx_msg void OnMeshChanged();
	afx_msg void OnGfxChanged();
	afx_msg void OnTimer(UINT_PTR);
	afx_msg void OnSize(UINT, int, int);
	afx_msg void OnEnterSizeMove();
	afx_msg void OnExitSizeMove();
	afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);
	afx_msg void OnDestroy();
	afx_msg LRESULT OnDxReinit(WPARAM, LPARAM);
	afx_msg void OnContextMenu(CWnd*, CPoint);

	CCustomStandardButton m_help, m_start, m_gen, m_close;
	CCustomStatic m_aiL, m_oppL, m_lenL, m_lapsL, m_themeL, m_invertL, m_meshL, m_gfxL, m_hint, m_status;
	CCustomComboBox m_ai, m_opp, m_len, m_laps, m_theme, m_invert, m_mesh, m_gfx;
	CS3rView m_view;
	CToolTipCtrl m_tooltip;
	void ApplyGfxQuality(BOOL rebuildRt);

	struct S3rKnot { float x, y, z; };
	struct S3rCraft {
		float x, y, z;
		float yaw, pitch, roll;
		float yawRate; // 旋回慣性（急カーブ不可）
		float vx, vy, vz;
		float fuel, hp;
		float throttle; // 0..1 ペダル（平滑）
		float rpm;      // 0..1 アイドル〜レッドゾーン
		float pathT;
		float lapProgress;
		int lap;
		int rank;
		int alive;
		int isPlayer;
		int colorIdx;
		float boostT, slowT, agilityT, fogT, dofT, flashT;
		float nitroT;   // ニトロ発動中の残り秒
		int nitroStock; // 所持ニトロ数
		float smokeT;
		float explodeT; // 爆破演出残り秒
		float dmgAccum; // 被弾累積（回復ゾーンでも減らさない）
		float hitFlashT;
		float fxEmitT;
		float fxHitCool;
		float bestLap;
		float raceTime;
		float finishTime;
		int finished;
		int retired; // 1=高速シミュでも到達できずリタイア
		float aiSteerBias;
		float aiSkill;
		float aiWeaveAmp;   // ラインからの横・縦ゆらぎ（個体差）
		float aiBrakeHabit; // カーブでブレーキする癖 0..1
		// 帯上の最終位置（コースアウト復帰地点）
		float chkX, chkY, chkZ;
		float chkYaw, chkPitch;
		float chkPathT;
		float offBandT;
		float courseOutCool;
		int offBand; // 1=帯外フリー走行中
		float obsHitCool; // >0 の間は障害HPを重ねない（押し出しは毎フレ）
		float craftHitCool; // >0 の間は機体接触HPを重ねない
		float craftKnockT; // 接触ノック中はレールに戻さない
		float aiCutT; // ショートカット合流目標 pathT（未使用時 -1）
		float aiCutTimer;
		float aiCutCool; // >0 の間は通常ライン走行（カット禁止・中央固定）
		wchar_t name[16];
		float lapTimes[12];
		int lapTimesN;
	};
	void RetireCraft(S3rCraft& c);
	int CountAiRetired() const;
	int MaxAiRetire() const;
	void SpawnBlast(float x, float y, float z);
	void TickBlast(float dt);
	void ApplyCraftDamage(S3rCraft& c, float dmg, int flash);
	void SpawnFxBurst(int kind, float x, float y, float z, float nx, float ny, float nz, int count, float speed, float r, float g, float b);
	void TickFx(float dt);
	struct S3rFx {
		float x, y, z;
		float vx, vy, vz;
		float life, lifeMax, size;
		float r, g, b;
		int kind;
	};
	void RespawnCraftToCheckpoint(S3rCraft& c, float fuelAmt, float cool);
	void TickEngine(S3rCraft& c, float thrIn, int brake, float dt);
	BOOL TryUseNitro(S3rCraft& c);
	float NitroSpeedMul(const S3rCraft& c) const;
	float NitroThrustMul(const S3rCraft& c) const;
	// ショートカット失敗／帯外危険時：帯中央へ戻しライン固定へ
	void AbortAiToLine(S3rCraft& c, float lineLockSec);
	void ApplyStartGridPose(S3rCraft& c, int i);
	void AlignCraftToPath(S3rCraft& c, float lookAhead=0.02f);
	float FinishSimRailSpeed(const S3rCraft& c) const;
	struct S3rObs {
		float x, y, z;
		float yaw, pitch;
		float sx, sy, sz;
		int kind;
		float damage;
		float pathT;
		int hazard; // 0=景色のみ（衝突ダメージなし）
	};
	struct S3rItem {
		float x, y, z;
		int kind;
		int taken;
		float spin;
		float pathT;
	};
	struct S3rMesh {
		float* v; // xyz nxnynz uv rgba interleaved as float packs via S3RVertex in cpp
		UINT* idx;
		int nv, ni;
	};

	S3rKnot m_knots[S3R_SPLINE_MAX];
	int m_knotN;
	float m_pathLen;
	float m_pathSampleXYZ[S3R_PATH_SAMPLES][3];
	float m_pathSampleT[S3R_PATH_SAMPLES];
	float m_pathCumLen[S3R_PATH_SAMPLES];

	S3rCraft m_crafts[S3R_MAX_CRAFT];
	int m_craftN;
	S3rObs m_obs[S3R_MAX_OBS];
	int m_obsN;
	S3rItem m_items[S3R_MAX_ITEMS];
	int m_itemN;

	// Procedural craft base mesh (instance via color)
	float m_craftVert[S3R_CRAFT_VMAX * 16];
	UINT m_craftIdx[S3R_CRAFT_IMAX];
	int m_craftNv, m_craftNi;
	int m_craftMeshI0[S3R_MAX_CRAFT];
	int m_craftMeshNi[S3R_MAX_CRAFT];
	float m_obsVert[S3R_OBS_VMAX * 16];
	UINT m_obsIdx[S3R_OBS_IMAX];
	int m_obsNv, m_obsNi;

	int m_phase;
	float m_countT;
	int m_countShown;
	float m_podiumT;
	float m_finishSimT; // FINISH中の裏シミュレーション累計秒
	int m_aiRaceLv; // レース開始時のAI難易度（0..4）
	int m_podiumOrder[3];
	float m_confetti[96][6]; // x y z vx vy life
	float m_blast[S3R_BLAST_N][7]; // x y z vx vy vz life
	int m_blastCursor;
	S3rFx m_fx[S3R_FX_N];
	int m_fxCursor;
	int m_themeActive;
	int m_layoutKind; // 0楕円 1八の字 2スタジアム 3箱型凸 4腎臓凹 5ピーナッツ 6三角凸
	int m_lapsTarget;
	float m_bandHalf;
	float m_camYawOff, m_camPitchOff;
	float m_camZoom;
	float m_camSx, m_camSy, m_camSz; // 酔い対策：カメラ位置スムーズ
	float m_camAx, m_camAy, m_camAz; // 注視点スムーズ
	int m_camSmoothInit;
	float m_camTunnelT; // トンネル内カメラへのゆっくり補間 0..1
	float m_frameDt; // TickFrame の dt。カメラ補間用
	int m_lookback;
	int m_accelHeld, m_brakeHeld;
	int m_nitroBtnHeld;
	int m_mouseLook;
	CPoint m_lastMouse;
	DWORD m_lastTick;
	int m_inTick;
	int m_sizing;
	int m_dxRecoverTries;
	DWORD m_rng;
	DWORD m_genSeed;
	DWORD m_spaceToggleTick;
	int m_baseTempoPos;
	int m_basePitchPos;
	float m_anim;
	float m_raceClock;
	float m_playerSpdEma; // 自機の実効速度（低難易度AIの基準）
	int m_playerAccel;
	int m_wrongWay;
	float m_overlayHold; // LAP/COURSE OUT 表示の優先保持
	float m_sfxHitCool;
	CStringW m_hudBakeText;
	CStringW m_clearBakeText;
	float m_clearBakeA;
	int m_hudDirty;
	int m_gaugeKmhQ, m_gaugeRpmQ;
	int m_clearDirty;
	int m_standDirty;
	float m_reverbFogBoost;
	float m_eqDofBoost;
	float m_windX, m_windY, m_windZ, m_windGust; // 空力：風（自機・AI共通）
	float SkyYawRateCap(const S3rCraft& c) const;
	void TickSkyWind(float dt);
	float m_podiumBaseX, m_podiumBaseY, m_podiumBaseZ;
	float m_demoCamT; // 俯瞰オービット角
	float m_demoCamElev; // 俯瞰の高さバイアス
	float m_demoMidX, m_demoMidY, m_demoMidZ, m_demoRad;
	float m_hm[S3R_HM_N * S3R_HM_N];
	float m_hmRaw[S3R_HM_N * S3R_HM_N];
	float m_hmPathDist[S3R_HM_N * S3R_HM_N];
	float m_hmPathY[S3R_HM_N * S3R_HM_N];
	unsigned char m_pathDeep[S3R_PATH_SAMPLES];
	unsigned char m_pathWet[S3R_PATH_SAMPLES];
	unsigned char m_pathHeal[S3R_PATH_SAMPLES]; // 1=中央レーンでも HP 回復する区間
	float m_hmX0, m_hmZ0, m_hmStep;
	int m_hmReady;
	float m_waterY;
	float m_carveX0[S3R_CARVE_MAX], m_carveY0[S3R_CARVE_MAX], m_carveZ0[S3R_CARVE_MAX];
	float m_carveX1[S3R_CARVE_MAX], m_carveY1[S3R_CARVE_MAX], m_carveZ1[S3R_CARVE_MAX];
	int m_carveCeil[S3R_CARVE_MAX];
	int m_carveN;
};

void OpenSoft3DRaceModeless(CWnd*);
void CloseSoft3DRaceIfOpen();
BOOL IsSoft3DRaceActive();
BOOL IsSoft3DRaceOpen();
BOOL Soft3DRacePreTranslate(MSG* pMsg);
void Soft3DRaceOnTimerp();
