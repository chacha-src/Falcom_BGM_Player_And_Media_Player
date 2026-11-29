// Mp3Image.cpp : 実装ファイル
//

#include "stdafx.h"
#include "ogg.h"
#include "Mp3Image.h"
#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>
#include "oggDlg.h"
#include "CImageBase.h"
#include <objidl.h>
#include <GdiPlus.h>
// using namespace Gdiplus;
#pragma comment (lib,"Gdiplus.lib")
extern BOOL miw;
extern CMp3Image *mi;
extern int killw1;
extern OggVorbis_File vf_arr[2];
extern OggVorbis_File* g_vfPtr;
#define vf (*g_vfPtr)
extern ULONGLONG po;

static bool FindId3ApicInBuffer(const BYTE* bufimage, int scanLen, ULONGLONG baseOffset, ULONGLONG& absImagePos, UINT& size)
{
	if (!bufimage || scanLen < 20)
		return false;
	for (int j = 0; j < scanLen - 10; j++) {
		if (bufimage[j] != 0x41 || bufimage[j + 1] != 0x50 || bufimage[j + 2] != 0x49 || bufimage[j + 3] != 0x43)
			continue;
		size = (UINT)bufimage[j + 4];
		size <<= 8;
		size |= (UINT)bufimage[j + 5];
		size <<= 8;
		size |= (UINT)bufimage[j + 6];
		size <<= 8;
		size |= (UINT)bufimage[j + 7];
		ULONGLONG enc = bufimage[j + 10];
		ULONGLONG rel = (ULONGLONG)j + (4 + 4 + 3 + 6);
		int flg = 0;
		for (; rel < (ULONGLONG)scanLen; rel++) {
			if (bufimage[rel] == 0)
				break;
		}
		rel += 2;
		if (rel < (ULONGLONG)scanLen && (bufimage[rel] == 0xff || bufimage[rel] == 0xfe)) {
			for (; rel < (ULONGLONG)scanLen; rel++) {
				if (enc == 1) {
					if (bufimage[rel] == 0 && bufimage[rel + 1] == 0) {
						if (rel + 2 < (ULONGLONG)scanLen && bufimage[rel + 1] == 0 && bufimage[rel + 2] == 0)
							flg = 1;
						break;
					}
				}
				else {
					if (bufimage[rel] == 0) {
						flg = 1;
						break;
					}
				}
			}
			if (rel >= (ULONGLONG)scanLen)
				return false;
			rel += (ULONGLONG)flg;
			if (enc == 1)
				rel += 2;
		}
		else {
			rel++;
		}
		absImagePos = baseOffset + rel;
		return (size > 0);
	}
	return false;
}

static bool TryWavRiffId3Apic(CFile& ff, BYTE* buf, int bufCap, ULONGLONG& absImagePos, UINT& size)
{
	const ULONGLONG fileLen = ff.GetLength();
	if (fileLen < 12 || !buf || bufCap < 20)
		return false;
	BYTE riff[12];
	ff.SeekToBegin();
	if (ff.Read(riff, 12) != 12)
		return false;
	if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0)
		return false;
	ULONGLONG pos = 12;
	while (pos + 8 <= fileLen) {
		ff.Seek((LONGLONG)pos, CFile::begin);
		DWORD chunkId = 0, chunkSize = 0;
		if (ff.Read(&chunkId, 4) != 4 || ff.Read(&chunkSize, 4) != 4)
			break;
		ULONGLONG dataOff = pos + 8;
		ULONGLONG nextPos = pos + 8ULL + (ULONGLONG)((chunkSize + 1) & ~1u);
		if (nextPos > fileLen)
			break;
		if (chunkId == 0x20336469) {
			int readLen = (int)chunkSize;
			if (readLen > bufCap)
				readLen = bufCap;
			if (readLen < 20)
				break;
			ZeroMemory(buf, readLen + 1);
			ff.Seek((LONGLONG)dataOff, CFile::begin);
			if (ff.Read(buf, readLen) != (UINT)readLen)
				return false;
			return FindId3ApicInBuffer(buf, readLen, dataOff, absImagePos, size);
		}
		pos = nextPos;
	}
	return false;
}

void CMp3Image::OnNcDestroy()
{
	CCustomBlurDialogBase::OnNcDestroy();

	// TODO: ここにメッセージ ハンドラ コードを追加します。
	killw1=1;
}
// CMp3Image ダイアログ

IMPLEMENT_DYNAMIC(CMp3Image, CCustomBlurDialogBase)

CMp3Image::CMp3Image(CWnd* pParent /*=NULL*/)
	: CCustomBlurDialogBase(CMp3Image::IDD, pParent)
{
m_hIcon = AfxGetApp()->LoadIcon(IDI_PL);
}

CMp3Image::~CMp3Image()
{
}

void CMp3Image::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_STATIC1, m_x);
	DDX_Control(pDX, IDC_STATIC2, m_y);
	DDX_Control(pDX, IDOK, m_close);
}


BEGIN_MESSAGE_MAP(CMp3Image, CCustomBlurDialogBase)
	ON_WM_SYSCOMMAND()
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_WM_NCDESTROY()
	ON_WM_CREATE()
	ON_WM_CLOSE()
	ON_BN_CLICKED(IDOK, OnBnClickedOk)
	ON_WM_SIZE()
	ON_WM_SIZING()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_RBUTTONDOWN()
	ON_WM_CTLCOLOR()
	ON_WM_ERASEBKGND()
	ON_WM_DWMCOMPOSITIONCHANGED()
	ON_WM_TIMER()
END_MESSAGE_MAP()

BYTE bufimage[0x30000f];
// CMp3Image メッセージ ハンドラ
extern BYTE offenc[7];
float hD1;
//IWICImagingFactory* pWICImagingFactory = NULL;
//ID2D1Factory* pD2d1Factory = NULL;
//D2D1HwndRenderTarget* pRenderTarget = NULL;
int fff = 0;

extern save savedata;

BOOL CMp3Image::OnInitDialog()
{
	CCustomBlurDialogBase::OnInitDialog();
	fff = 1;

	// TODO:  ここに初期化を追加してください




	// Get desktop dc
	CDC *desktopDc = GetDC();
	// Get native resolution
	int horizontalDPI = GetDeviceCaps(desktopDc->m_hDC, LOGPIXELSX);
	hD1 = (float)(horizontalDPI) / (96.0f);
	SetStretchBltMode(dc.m_hDC, COLORONCOLOR);
	ReleaseDC(desktopDc);

/*	HMODULE hDwmLib = ::LoadLibrary(_T("dwmapi.dll"));
	if (hDwmLib) {
		typedef HRESULT(__stdcall* FnDwmExtendFrameIntoClientArea)(HWND hWnd, const MARGINS* pMargins);
		FnDwmExtendFrameIntoClientArea pfnDwmExtendFrameIntoClientArea = (FnDwmExtendFrameIntoClientArea)::GetProcAddress(hDwmLib, "DwmExtendFrameIntoClientArea");
		if (pfnDwmExtendFrameIntoClientArea) {
			MARGINS margins = { -1, -1, -1, -1 };
			pfnDwmExtendFrameIntoClientArea(m_hWnd, &margins);
			::FreeLibrary(hDwmLib);
		}
	}
*/
	m_pDlgColor = NULL;


	nnn=1;
	RECT r,rect;
	GetClientRect(&r);
	r.right = r.bottom;
	SetWindowPos(NULL, 0, 0, r.right + 100, r.bottom, SWP_NOMOVE | SWP_NOZORDER);
#if 0
	::CoInitializeEx(NULL, COINIT_MULTITHREADED);
	::CoCreateInstance(CLSID_WICImagingFactory1, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pWICImagingFactory));
	::D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &pD2d1Factory);
	int x2, y2;
	RECT deskrc;
	int x1, y1;
	// 画面中央へ配置
	GetWindowRect(&rect);
	x2 = GetSystemMetrics(SM_CXFULLSCREEN);
	y2 = GetSystemMetrics(SM_CYFULLSCREEN);
	x1 = (x2 - (rect.right - rect.left)) / 2;
	y1 = (y2 - (rect.bottom - rect.top)) / 2;

	SetWindowPos(NULL, x1, y1, (rect.bottom - rect.top), (rect.bottom - rect.top), SWP_SHOWWINDOW);
	GetWindowRect(&rect);
	D2D1_SIZE_U oPixelSize = {
					  rect.bottom * hD1
					, rect.bottom* hD1
	};

	D2D1_RENDER_TARGET_PROPERTIES oRenderTargetProperties = D2D1::RenderTargetProperties();

	D2D1_HWND_RENDER_TARGET_PROPERTIES oHwndRenderTargetProperties = D2D1::HwndRenderTargetProperties(m_hWnd, oPixelSize);

	pD2d1Factory->CreateHwndRenderTarget(
		oRenderTargetProperties
		, oHwndRenderTargetProperties
		, &pRenderTarget
	);
#endif
	rcm.top=0;rcm.left=0;rcm.right=r.right;rcm.bottom=r.bottom;
//	m_close.MoveWindow(r.right-50 * hD1,50 * hD1,50 * hD1,50 * hD1);
	//m_x.MoveWindow(r.right-50* hD1,110 * hD1,50 * hD1,50 * hD1);
	//m_y.MoveWindow(r.right-50* hD1,140 * hD1,50 * hD1,50 * hD1);
	fff = 0;
	return TRUE;  // return TRUE unless you set the focus to a control
	// 例外 : OCX プロパティ ページは必ず FALSE を返します。
}
extern COggDlg *og;
CRect grect;
extern int oggf;
//extern TCHAR karento2[1024];
void CMp3Image::OnPaint()
{
	CPaintDC dcc(this); // 描画用のデバイス コンテキスト
/*	if (IsIconic())
	{

		SendMessage(WM_ICONERASEBKGND, (WPARAM) dcc.GetSafehD1c(), 0);

		// クライアントの矩形領域内の中央
		int cxIcon = GetSystemMetrics(SM_CXICON);
		int cyIcon = GetSystemMetrics(SM_CYICON);
		CRect rect;
		GetClientRect(&rect);
		int x = (rect.Width() - cxIcon + 1) / 2;
		int y = (rect.Height() - cyIcon + 1) / 2;

		// アイコンを描画します。
		dcc.DrawIcon(x, y, m_hIcon);
	}
	else
	{
*/		//if(plf!=0) 
	CRect rect;
	GetClientRect(&rect);

	RECT r;
	GetClientRect(&r);
	const int capH = CCC_GetCustomCaptionHeight(m_hWnd);
	const int contentTop = (capH > 0) ? capH : 0;
	const int contentH = (r.bottom > contentTop) ? (r.bottom - contentTop) : r.bottom;
#if 1
	const int imgW = (int)((r.right - 100) * (xy));
	const int imgH = contentH;
#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1 && CCC_IsWin11()) {
		CDC memDC;
		memDC.CreateCompatibleDC(&dcc);
		CBitmap memBmp;
		memBmp.CreateCompatibleBitmap(&dcc, rect.Width(), rect.Height());
		CBitmap* pOldMem = memDC.SelectObject(&memBmp);
		memDC.FillSolidRect(0, 0, rect.Width(), rect.Height(), RGB(0, 0, 0));
		SetStretchBltMode(memDC.m_hDC, HALFTONE);
		SetBrushOrgEx(memDC.m_hDC, 0, 0, NULL);
		memDC.StretchBlt(0, contentTop, imgW, imgH, &dc, 0, 0, x, y, SRCCOPY);
		CCC_BlitChromaNF(dcc.m_hDC, 0, 0, rect.Width(), rect.Height(),
			memDC.GetSafeHdc(), 0, 0, RGB(0, 0, 0));
		memDC.SelectObject(pOldMem);
	}
	else
#endif
	{
		CBrush brush(RGB(0, 0, 0));
		if (contentTop > 0) {
			CRect body = rect;
			body.top = contentTop;
			dcc.FillRect(&body, &brush);
		}
		else {
			dcc.FillRect(&rect, &brush);
		}
		SetStretchBltMode(dcc.m_hDC, HALFTONE);
		SetBrushOrgEx(dcc.m_hDC, 0, 0, NULL);
		dcc.StretchBlt(0, contentTop, imgW, imgH, &dc, 0, 0, x, y, SRCCOPY);
	}
#endif
	//	m_x.MoveWindow((int)(rect.right - 50 * hD1), (int)(110 * hD1), (int)(50 * hD1), (int)(50 * hD1));
	//m_y.MoveWindow((int)(rect.right - 50 * hD1), (int)(140 * hD1), (int)(50 * hD1), (int)(50 * hD1));
	CString str;

	if (savedata.aero == 0) {
		SetTextColor(dcc, RGB(255, 255, 255));
		SetBkColor(dcc, RGB(0, 0, 0));
	} else {
		SetTextColor(dcc, RGB(0, 0, 0));
	}
	SetBkMode(dcc, TRANSPARENT);
	str.Format(L"X: %5d", x);
	dcc.TextOut((int)(rect.right - 50 * hD1), contentTop + (int)(110 * hD1), str);
	str.Format(L"Y: %5d", y);
	dcc.TextOut((int)(rect.right - 50 * hD1), contentTop + (int)(140 * hD1), str);
	CCC_CaptionPaint(dcc, m_hWnd);
#if 0 
	ULONG_PTR gdiplusToken;
	Gdiplus::GdiplusStartupInput gdiplusStartupInput;

	// Initialize GDI+.
	Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

	Gdiplus::Bitmap clImage(img, NULL);
	Gdiplus::Bitmap* pImage = NULL;
	pImage = Gdiplus::Bitmap::FromHBITMAP(img,NULL);

	// GDI+による描画
	Gdiplus::Graphics graphics(dcc);
	graphics.DrawImage(&clImage, 10000, 10000);

	// HBITMAPによるBitBlt描画
	Gdiplus::Color bkcolor(0x0, 0x0, 0xff);
	HBITMAP hBmp;
	HBITMAP hOld;
	HDC hMem;

	clImage.GetHBITMAP(bkcolor, &hBmp);
	hMem = CreateCompatibleDC(dcc);
	hOld = (HBITMAP)SelectObject(hMem, hBmp);
	GetClientRect(&r);
	//			r.right = r.bottom * xy;
	SetStretchBltMode(dcc.m_hDC, HALFTONE); //高画質モード
	SetBrushOrgEx(dcc.m_hDC, 0, 0, NULL); //ブラシのずれを防止
	if ((r.right - 100) * (xy) > x) {
		StretchBlt(dcc, 0, 0, (r.right - 100), r.bottom / (xy), hMem, 0, 0, x, y, SRCCOPY); //伸縮
	}
	else {
		StretchBlt(dcc, 0, 0, (r.right - 100) * (xy), r.bottom, hMem, 0, 0, x, y, SRCCOPY); //伸縮
	}
//	BitBlt(dcc, 0, 0, clImage.GetWidth(), clImage.GetHeight(), hMem, 0, 0, SRCCOPY);
	SelectObject(hMem, hOld);

	DeleteDC(hMem);

	// Finalize GDI+
	Gdiplus::GdiplusShutdown(gdiplusToken);
#endif

	//	}
}
int ip2 = 0;
extern int flacmode;
void CMp3Image::Load(CString s)
{
	CString s1, s2;
	const CString origPath = s;
	TCHAR env[256];
	GetEnvironmentVariable(_T("temp"), env, sizeof(env));
	s1 = env; s1 += "\\";
	s2 = s1;
	static volatile LONG s_miJacketTempSeq = 0;
	const LONG jkSeq = InterlockedIncrement(&s_miJacketTempSeq);
	CString jPng, jJpg, jBmp;
	jPng.Format(_T("jk%x_%lx.png"), (unsigned)::GetCurrentProcessId(), (long)jkSeq);
	jJpg.Format(_T("jk%x_%lx.jpg"), (unsigned)::GetCurrentProcessId(), (long)jkSeq);
	jBmp.Format(_T("jk%x_%lx.bmp"), (unsigned)::GetCurrentProcessId(), (long)jkSeq);

	char* cBit;
	HGLOBAL hG = NULL;
	IStream* stream = NULL;
	bool preloadedImage = false;

	CFile ff;
	if (ff.Open(s, CFile::modeRead | CFile::shareDenyWrite, NULL) == FALSE) {
		DestroyWindow();
		return;
	}
	UINT size;
	ULONGLONG i, enc;
	s.MakeLower();
	if (s.Right(3) == "mp3") {
		ZeroMemory(bufimage, 2005);
		ff.Read(bufimage, 2005);
		if (bufimage[0x14] == 0 || bufimage[0x14] == 3) enc = 0; else enc = 1;
		for (i = 0; i < 2000; i++) {
			if (bufimage[i] == 0x41 && bufimage[i + 1] == 0x50 && bufimage[i + 2] == 0x49 && bufimage[i + 3] == 0x43) {
				break;
			}
		}
		if (i == 2000) {
			DestroyWindow();
			return;
		}
		size = (UINT)bufimage[i + 4];
		size <<= 8;
		size |= (UINT)bufimage[i + 5];
		size <<= 8;
		size |= (UINT)bufimage[i + 6];
		size <<= 8;
		size |= (UINT)bufimage[i + 7];
		enc = bufimage[i + 10];
		i += (4 + 4 + 3 + 6);
		int flg = 0;
		if (bufimage[i] == 'p') { s1 += jPng; }
		else { s1 += jJpg; }
		s2 += jBmp;
		for (; i < 2000; i++) {
			if (bufimage[i] == 0)
				break;
		}
		i += 2;

		if ((bufimage[i] == 0xff || bufimage[i] == 0xfe)) {
			for (; i < 2000; i++) {
				if (enc == 1) {
					if (bufimage[i] == 0 && bufimage[i + 1] == 0) {
						if (bufimage[i + 1] == 0 && bufimage[i + 2] == 0)
							flg = 1;
						break;
					}
				}
				else {
					if (bufimage[i] == 0)
						flg = 1;
					break;
				}
			}
			if (i == 2000) {
				DestroyWindow();
				return;
			}
			i += flg;
			if (enc == 1)
				i += 2;
		}
		else i++;
	}
	else if (s.Right(3) == "m4a") {
		ZeroMemory(bufimage, sizeof(bufimage));
		ff.Read(bufimage, sizeof(bufimage));
		if (bufimage[0x14] == 0 || bufimage[0x14] == 3) enc = 0; else enc = 1;
		for (i = 0; i < 0x300000; i++) {// 00 06 5D 6A 64 61 74 61
			if (bufimage[i] == 0x63 && bufimage[i + 1] == 0x6f && bufimage[i + 2] == 0x76 && bufimage[i + 3] == 0x72 && bufimage[i + 8] == 0x64 && bufimage[i + 9] == 0x61 && bufimage[i + 10] == 0x74 && bufimage[i + 11] == 0x61) {
				break;
			}
		}
		if (i == 0x300000) {
			DestroyWindow();
			return;
		}
		i += 4;
		size = (UINT)bufimage[i];
		size <<= 8;
		size |= (UINT)bufimage[i + 1];
		size <<= 8;
		size |= (UINT)bufimage[i + 2];
		size <<= 8;
		size |= (UINT)bufimage[i + 3];
		size -= 16;

		i += 16;
		if (bufimage[i + 1] == 0x50 && bufimage[i + 2] == 0x4e && bufimage[i + 3] == 0x47) {
			s1 += jPng;
		}
		else {
			s1 += jJpg;
		}
		s2 += jBmp;
	}
	else if (s.Right(3) == "ogg" || s.Right(6) == ".qull3") {
		CString cc;
		int vfiii = FALSE;
		for (int iii = 0; iii < vf.vc->comments; iii++) {
#if _UNICODE
			WCHAR* f; f = new WCHAR[0x300000];
			MultiByteToWideChar(CP_UTF8, 0, vf.vc->user_comments[iii], -1, f, 0x300000);
			cc = f;
			delete[] f;
#else
			cc = vf.vc->user_comments[iii];
#endif
			if (cc.Left(23) == "METADATA_BLOCK_PICTURE=") {
				vfiii = TRUE;
				char* buf = vf.vc->user_comments[iii];
				buf += 23;//Base64
				int len;
				char* decode = b64_decode(buf, (int)strlen(buf), len);
				char* decodeFree = decode;
				const int picHdr = 16 + 16 + 9;
				if (!decode || len <= picHdr + 3) {
					if (decodeFree) free(decodeFree);
					continue;
				}
				if (decode[16 + 16 + 10] == 0x50 && decode[1 + 16 + 16 + 10] == 0x4e && decode[2 + 16 + 16 + 10] == 0x47) {
					s1 += jPng;
				}
				else {
					s1 += jJpg;
					decode += 1;
					len -= 1;
				}
				s2 += jBmp;
				if (len <= picHdr) {
					free(decodeFree);
					continue;
				}
				int payload = len - picHdr;
				for (int j = 0; j < payload; j++) {
					if (*(decode + len - j - 1) != 0) {
						payload -= j;
						break;
					}
				}
				if (payload <= 0) {
					free(decodeFree);
					continue;
				}
				hG = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, payload);
				if (!hG) { free(decodeFree); continue; }
				memcpy(hG, decode + picHdr, payload);
				CreateStreamOnHGlobal(hG, TRUE, &stream);
				free(decodeFree);
				break;
			}
		}
		if (vfiii == FALSE) {
			DestroyWindow();
			return;
		}
	}
	else if (s.Right(4).MakeLower() == "flac" || s.Right(6).MakeLower() == "qull3h" || s.Right(5).MakeLower() == "hires") {
		ZeroMemory(bufimage, sizeof(bufimage));
		ff.Read(bufimage, sizeof(bufimage));
		if (bufimage[0] == 0xBF) {
			BYTE offenc[7] = { 0xd9,0x3F,0x86,0x7B,0xC7,0x61,0xaa };
			int off = 0;
			for (int ll = 0; ll < sizeof(bufimage); ll++) {
				bufimage[ll] ^= offenc[off];
				off++; off %= 7;
			}
		}
		for (i = 0; i < 0x300000; i++) {// 00 06 5D 6A 64 61 74 61
			if (bufimage[i] == 'i' && bufimage[i + 1] == 'm' && bufimage[i + 2] == 'a' && bufimage[i + 3] == 'g' && bufimage[i + 4] == 'e' && bufimage[i + 5] == '/' && bufimage[i + 6] == 'j' && bufimage[i + 7] == 'p' && bufimage[i + 8] == 'e' && bufimage[i + 9] == 'g') {
				s1 += jJpg;
				i++;
				break;
			}
			if (bufimage[i] == 'i' && bufimage[i + 1] == 'm' && bufimage[i + 2] == 'a' && bufimage[i + 3] == 'g' && bufimage[i + 4] == 'e' && bufimage[i + 5] == '/' && bufimage[i + 6] == 'p' && bufimage[i + 7] == 'n' && bufimage[i + 8] == 'g') {
				s1 += jPng;
				break;
			}
		}
		if (i == 0x300000) {
			DestroyWindow();
			return;
		}
		i += 29;
		size = (UINT)bufimage[i];
		size <<= 8;
		size |= (UINT)bufimage[i + 1];
		size <<= 8;
		size |= (UINT)bufimage[i + 2];
		size <<= 8;
		size |= (UINT)bufimage[i + 3];

		i += 4;
		s2 += jBmp;
	}
	else if (s.Right(3) == "wav") {
		const int kScan = 512 * 1024;
		const ULONGLONG fLen = ff.GetLength();
		bool ok = false;
		auto tryRegion = [&](ULONGLONG off) -> bool {
			if (off >= fLen)
				return false;
			int regionLen = (fLen - off > (ULONGLONG)kScan) ? kScan : (int)(fLen - off);
			if (regionLen < 20)
				return false;
			ZeroMemory(bufimage, regionLen + 1);
			ff.Seek(off, CFile::begin);
			if ((UINT)ff.Read(bufimage, regionLen) != (UINT)regionLen)
				return false;
			ULONGLONG imgPos = 0;
			if (!FindId3ApicInBuffer(bufimage, regionLen, off, imgPos, size))
				return false;
			i = imgPos;
			s2 += jBmp;
			return true;
		};
		ok = tryRegion(0);
		if (!ok && fLen > (ULONGLONG)kScan)
			ok = tryRegion(fLen - (ULONGLONG)kScan);
		if (!ok)
			ok = TryWavRiffId3Apic(ff, bufimage, 0x300000, i, size);
		if (!ok) {
			ff.Close();
			static const TCHAR* kSidecarExts[] = { _T(".jpg"), _T(".jpeg"), _T(".png"), _T(".bmp") };
			int dot = origPath.ReverseFind(_T('.'));
			if (dot > 0) {
				CString base = origPath.Left(dot);
				for (int ei = 0; ei < 4; ei++) {
					CString sidecar = base + kSidecarExts[ei];
					if (::GetFileAttributes(sidecar) == INVALID_FILE_ATTRIBUTES)
						continue;
					if (img.Load(sidecar) != E_FAIL && !img.IsNull() && img.GetWidth() > 0) {
						preloadedImage = true;
						break;
					}
					if (!img.IsNull())
						img.Destroy();
				}
			}
			if (!preloadedImage) {
				DestroyWindow();
				return;
			}
		}
		else if (s2.IsEmpty()) {
			s2 += jBmp;
		}
	}
	else if (s.Right(3) == "dsf" || s.Right(3) == "dff" || s.Right(3) == "wsd") {
		const int kScan = 512 * 1024;
		const ULONGLONG fLen = ff.GetLength();
		bool ok = false;
		auto tryRegion = [&](ULONGLONG off, bool requireId3) -> bool {
			if (off >= fLen)
				return false;
			int scanLen = (fLen - off > (ULONGLONG)kScan) ? kScan : (int)(fLen - off);
			if (scanLen < 20)
				return false;
			ZeroMemory(bufimage, scanLen + 1);
			ff.Seek(off, CFile::begin);
			if ((UINT)ff.Read(bufimage, scanLen) != (UINT)scanLen)
				return false;
			if (requireId3 && (bufimage[0] != 'I' || bufimage[1] != 'D' || bufimage[2] != '3'))
				return false;
			ULONGLONG imgPos = 0;
			if (!FindId3ApicInBuffer(bufimage, scanLen, off, imgPos, size))
				return false;
			i = imgPos;
			s2 += jBmp;
			return true;
		};
		if (po > 0 && po < fLen)
			ok = tryRegion(po, true);
		if (!ok)
			ok = tryRegion(0, false);
		if (!ok && fLen > (ULONGLONG)kScan)
			ok = tryRegion(fLen - (ULONGLONG)kScan, false);
		if (!ok) {
			DestroyWindow();
			return;
		}
	}

	if (!preloadedImage && !(s.Right(3) == "ogg" || s.Right(6) == ".qull3")) {
		//int ijk = i;
		//CFile fff;
		//if (fff.Open(s1, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive, NULL) == FALSE){
		//	int a = 0;
		//}
		//i = ijk;
		//ff.SeekToBegin();
		//ff.Seek(i, CFile::begin);
		//char *b = new char[size];
		//ff.Read(b, size);
		//fff.Write(b, size);
		//delete[] b;
		//ff.Close();
		//fff.Close();
		hG = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, size);
		ff.SeekToBegin();
		ff.Seek(i, CFile::begin);
		char* cBit = new char[size];
		ff.Read(cBit, size);
		ff.Close();
		if ((s.Right(6).MakeLower() == L"qull3h" || s.Right(5).MakeLower() == L"hires") && flacmode == 1) {
			BYTE offenc[7] = { 0xd9,0x3F,0x86,0x7B,0xC7,0x61,0xaa };
			int off = i % 7;
			for (int ll = 0; ll < size; ll++) {
				cBit[ll] ^= offenc[off];
				off++; off %= 7;
			}
		}
		memcpy(hG, cBit, size);
		delete[] cBit;
		CreateStreamOnHGlobal(hG, TRUE, &stream);

	}

	cdc0 = GetDC();
	if (!preloadedImage && img.Load(stream) == E_FAIL) {
		MessageBox(LL14(L"画像データが開けません。", L"Could not open image data.", L"Impossible d'ouvrir les donnees image.", L"Impossibile aprire i dati immagine.", L"No se puede abrir la imagen.", L"이미지 데이터를 열 수 없습니다.", L"无法打开图像数据。", L"تعذر فتح بيانات الصورة.", L"Не удалось открыть данные изображения.", L"Bilddaten konnten nicht geoffnet werden.", L"Nao foi possivel abrir os dados da imagem.", L"Kan afbeeldingsgegevens niet openen.", L"Nie można otworzyć danych obrazu.", L"Görüntü verileri açılamadı."));
		GlobalFree(hG);
		DestroyWindow();
		return;
	}
	y = img.GetHeight();
	x = img.GetWidth();
	//	if(img.Save(s2)!=S_OK){MessageBox(_T("プログラムにバグがあるか未対応形式です。"));
	//	GlobalFree(hG);
	//	DestroyWindow();
	//			return;}
		//CFile::Remove(s1);
		//bmpsub = CBitmap::FromHandle(img);
	//	HBITMAP hbmp = (HBITMAP)::LoadImage(
	//    NULL, s2, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION );
	dc.CreateCompatibleDC(NULL);
	//	bmpsub = CBitmap::FromHandle( hbmp );
	bmp1.CreateCompatibleBitmap(cdc0, img.GetWidth(), img.GetHeight());
	dc.SelectObject(&bmp1);
	img.BitBlt(dc.m_hDC, 0, 0);
	//	dc.BitBlt(0, 0, img.GetWidth(), img.GetHeight(), img., 0, 0, SRCCOPY);

	xy = (double)img.GetWidth() / (double)img.GetHeight();

	ReleaseDC(cdc0);

	//CFile::Remove(s2);

	CString str;
	str.Format(_T("X: %4d"), x);
	m_x.SetWindowText(str);
	str.Format(_T("Y: %4d"), y);
	m_y.SetWindowText(str);
	// window枠の大きさと位置設定
	RECT rect;
	GetWindowRect(&rect);
	// windowの横の大きさを計算

	SetWindowPos(NULL, 0, 0, rect.right + 100, rect.bottom, SWP_NOMOVE | SWP_NOZORDER);
	// 大きさ変更後の位置を獲得
	GetWindowRect(&rect);
	GetWindowRect(&grect);
	rcm.top = 0; rcm.left = 0; rcm.right = grect.right; rcm.bottom = grect.bottom;
	int x2, y2;
	RECT deskrc;
	int x1, y1;
	// 画面中央へ配置
	x2 = GetSystemMetrics(SM_CXFULLSCREEN);
	y2 = GetSystemMetrics(SM_CYFULLSCREEN);
	x1 = (x2 - (rect.right - rect.left)) / 2;
	y1 = (y2 - (rect.bottom - rect.top)) / 2;

	SetWindowPos(NULL, x1, y1, (rect.bottom - rect.top), (rect.bottom - rect.top), SWP_SHOWWINDOW);
	// 閉じる、x、yの表示位置を変更
	GetClientRect(&rect);
	rcm.top = 0; rcm.left = 0; rcm.right = rect.right; rcm.bottom = rect.bottom;
	m_close.MoveWindow((int)(rect.right - 50 * hD1), (int)(50 * hD1), (int)(50 * hD1), (int)(50 * hD1));
	m_x.MoveWindow((int)(rect.right - 50 * hD1), (int)(110 * hD1), (int)(50 * hD1), (int)(50 * hD1));
	m_y.MoveWindow((int)(rect.right - 50 * hD1), (int)(140 * hD1), (int)(50 * hD1), (int)(50 * hD1));

	RECT r;
	GetWindowRect(&r);
#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1) {
		ApplyDwmBlur();
	}
#endif

	::SetWindowPos(this->m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

	//	xy = (double)r.right / (double)grect.right;
	Invalidate(FALSE);
//	InvalidateRect(&rect,FALSE);
	GlobalFree(hG);
}




extern save savedata;
int CMp3Image::Create(CWnd* pWnd)
{
	m_pParent = NULL;
	const BOOL bret = CCustomBlurDialogBase::Create(CMp3Image::IDD, this);

    if( bret == TRUE)
        ShowWindow( SW_SHOW);
    return bret;
}

void CMp3Image::OnClose()
{
	// TODO: ここにメッセージ ハンドラ コードを追加するか、既定の処理を呼び出します。
	nnn=0;
	DestroyWindow();

	CCustomBlurDialogBase::OnClose();
}

BOOL CMp3Image::DestroyWindow()
{
	// TODO: ここに特定なコードを追加するか、もしくは基本クラスを呼び出してください。
	img.Destroy();
	BOOL rr=CCustomBlurDialogBase::DestroyWindow();
	mi = NULL;
	if(nnn)
		delete this;
	miw=0;
	return rr;
}
void CMp3Image::OnBnClickedOk()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	DestroyWindow();

}

void CMp3Image::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogBase::OnSize(nType, cx, cy);

	// TODO: ここにメッセージ ハンドラ コードを追加します。
	Invalidate(FALSE);
}

void CMp3Image::OnSizing(UINT fwSide, LPRECT pRect)
{
	CCustomBlurDialogBase::OnSizing(fwSide, pRect);
	RECT r,rr;
	// TODO: この位置にメッセージ ハンドラ用のコードを追加してください
	 //左右比を保つ
	r.bottom=rcm.bottom;r.top=rcm.top;
	r.right=rcm.right;r.left=rcm.left;
    int     width,height;
	int x,y;
	double _x1,_y1;
    width=r.right-r.left;
    height=r.bottom-r.top;
	x=r.bottom-r.top; y=r.right-r.left;xx=(double)y; yy=(double)x;//動画の画像の大きさを獲得
	r.bottom=pRect->bottom;	r.top=pRect->top;
	r.right=pRect->right;	r.left=pRect->left;
	x1=r.bottom - r.top; y1_=r.right - r.left;xx1=(double)y1_; yy1_=(double)x1;//現在のサイズ獲得
	_x1=xx1/xx;
	_y1=yy1_/yy;
	switch(fwSide){
		case WMSZ_TOP:
		case WMSZ_BOTTOM:
			pRect->right=pRect->left+(int)(width*_y1)-(GetSystemMetrics(SM_CYSIZEFRAME)+::GetSystemMetrics(SM_CYCAPTION));
			break;
		case WMSZ_LEFT:
        case WMSZ_RIGHT:
			pRect->bottom=pRect->top+(int)(height*_x1)+(GetSystemMetrics(SM_CYSIZEFRAME)+::GetSystemMetrics(SM_CYCAPTION));
			break;
		case WMSZ_BOTTOMRIGHT:
			if(((double)width<(double)height))
				pRect->right=pRect->left+(int)(width*_y1);
			else
				pRect->bottom=pRect->top+(int)(height*_x1);
			break;
		case    WMSZ_TOPLEFT:
			if(((double)width<(double)height))
                pRect->left=pRect->right-(int)(width*_y1);
            else
                pRect->top=pRect->bottom-(int)(height*_x1);
			break;
 		case    WMSZ_TOPRIGHT:
			if(((double)width<(double)height))
				pRect->right=pRect->left+(int)(width*_y1);
            else
                pRect->top=pRect->bottom-(int)(height*_x1);
			break;
		case    WMSZ_BOTTOMLEFT:
			if(((double)width<(double)height))
                pRect->left=pRect->right-(int)(width*_y1);
            else
				pRect->bottom=pRect->top+(int)(height*_x1);
			break;
	}
	RECT rrr;
	GetClientRect(&rrr);
	m_close.MoveWindow((int)(rrr.right - 50.0f * hD1), (int)(50.0f * hD1), (int)(50.0f * hD1), (int)(50.0f * hD1));
	m_x.MoveWindow((int)(rrr.right - 50.0f * hD1), (int)(110.0f * hD1), (int)(50.0f * hD1), (int)(50.0f * hD1));
	m_y.MoveWindow((int)(rrr.right - 50.0f * hD1), (int)(140.0f * hD1), (int)(50.0f * hD1), (int)(50.0f * hD1));
	//SetWindowPos(NULL, 0,0,pRect->right, pRect->bottom,   SWP_NOMOVE|SWP_NOOWNERZORDER);
	::SetWindowPos(this->m_hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	::SetWindowPos(this->m_hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

	Invalidate(FALSE);
}

CPoint m_pointOld1;
BOOL m_bMoving1 = FALSE;


void CMp3Image::OnLButtonDown(UINT nFlags, CPoint point)
{
	// TODO: ここにメッセージ ハンドラー コードを追加するか、既定の処理を呼び出します。
	m_bMoving1 = TRUE;
	SetCapture();
	m_pointOld1 = point;

	CCustomBlurDialogBase::OnLButtonDown(nFlags, point);
}



void CMp3Image::OnLButtonUp(UINT nFlags, CPoint point)
{
	// TODO: ここにメッセージ ハンドラー コードを追加するか、既定の処理を呼び出します。
	if (m_bMoving1 == TRUE) {
		// ドラッグ中だった場合
		m_bMoving1 = FALSE;
		::ReleaseCapture();
	}

	CCustomBlurDialogBase::OnLButtonUp(nFlags, point);
}


void CMp3Image::OnMouseMove(UINT nFlags, CPoint point)
{
	// TODO: ここにメッセージ ハンドラー コードを追加するか、既定の処理を呼び出します。
	if (m_bMoving1 == TRUE) {
		CRect rect;
		GetWindowRect(&rect);
		rect.left += (point.x - m_pointOld1.x);
		rect.right += (point.x - m_pointOld1.x);
		rect.top += (point.y - m_pointOld1.y);
		rect.bottom += (point.y - m_pointOld1.y);
		SetWindowPos(NULL, rect.left, rect.top,
			rect.right - rect.left, rect.bottom - rect.top,
			SWP_NOOWNERZORDER);
	}
	CCustomBlurDialogBase::OnMouseMove(nFlags, point);
}


void CMp3Image::OnRButtonDown(UINT nFlags, CPoint point)
{
	(void)nFlags;
	ClientToScreen(&point);
	CCustomPopupMenu menu;
	menu.AddCommand(IDOK,
		LL14(L"閉じる", L"Close", L"Fermer", L"Chiudi", L"Cerrar", L"닫기", L"关闭", L"إغلاق", L"Закрыть", L"Schließen", L"Fechar", L"Sluiten", L"Zamknij", L"Kapat"),
		LL14(L"ジャケット表示を閉じる", L"Close jacket view", L"Fermer la pochette", L"Chiudi la copertina", L"Cerrar la carátula", L"재킷 보기 닫기", L"关闭封面显示", L"إغلاق الغلاف", L"Закрыть обложку", L"Cover schließen", L"Fechar a capa", L"Hoes sluiten", L"Zamknij okladke", L"Kapak gorunumunu kapat"));
	const UINT cmd = menu.Track(point, this);
	if (cmd == IDOK)
		SendMessage(WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
	::SetWindowPos(this->m_hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	::SetWindowPos(this->m_hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}


HBRUSH CMp3Image::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
//	pDC->SetTextColor(RGB(255, 0, 0));
//	pDC->SetBkMode(TRANSPARENT);
//	return (HBRUSH)::GetStockObject(BLACK_BRUSH);
 
	return CCustomBlurDialogBase::OnCtlColor(pDC, pWnd, nCtlColor);
}


BOOL CMp3Image::OnEraseBkgnd(CDC* pDC)
{
	// TODO: ここにメッセージ ハンドラー コードを追加するか、既定の処理を呼び出します。
/*	BOOL fDwmEnabled = FALSE;
	RECT rect = { 0 };
	DwmIsCompositionEnabled(&fDwmEnabled);
	GetClipBox((HDC)pDC->m_hDC, &rect);
	HBRUSH hBrush = NULL;
	//デスクトップコンポジションの有効・無効によって背景に使用するブラシを決定
	hBrush = fDwmEnabled ? (HBRUSH)GetStockObject(BLACK_BRUSH) : GetSysColorBrush(COLOR_BTNFACE);
	LONG oldBottom = 0;
	//クライアント領域の上部20ピクセル(ガラス効果)の背景を描画
	oldBottom = rect.bottom;
	rect.bottom = rect.top;
	FillRect((HDC)pDC->m_hDC, &rect, hBrush);

	//クライアント領域の残りの下部の背景を描画
	hBrush = GetSysColorBrush(COLOR_BTNFACE);
	rect.top += 20;
	rect.bottom = oldBottom;
	FillRect((HDC)pDC->m_hDC, &rect, hBrush);
	*/
	return CCustomBlurDialogBase::OnEraseBkgnd(pDC);
}


void CMp3Image::OnCompositionChanged()
{
	// この機能には Windows Vista 以降のバージョンが必要です。
	// シンボル _WIN32_WINNT は >= 0x0600 にする必要があります。
	// TODO: ここにメッセージ ハンドラー コードを追加するか、既定の処理を呼び出します。
//	BOOL fDwmEnabled = FALSE;
//	MARGINS margins = { -1, -1, -1, -1 };
//	DwmIsCompositionEnabled(&fDwmEnabled);
//	if (fDwmEnabled)
//		DwmExtendFrameIntoClientArea(m_hWnd, &margins);

	CCustomBlurDialogBase::OnCompositionChanged();
}

void CMp3Image::OnTimer(UINT_PTR nIDEvent)
{
	// TODO: ここにメッセージ ハンドラー コードを追加するか、既定の処理を呼び出します。
	if (nIDEvent == 4923) {
		KillTimer(4923);
		if (ip2 != 0) return;
		::SetWindowPos(m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		SetTimer(4930, 10, NULL);
		ip2 = 3;
	}
	if (nIDEvent == 4924) {
		KillTimer(4924);
		if (ip2 != 0) return;
		::SetWindowPos(m_hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		SetTimer(4930, 10, NULL);
		ip2 = 3;
	}
	if (nIDEvent == 4930) {
		ip2--;
		if (ip2 == 0) {
			KillTimer(4930);
		}
	}


	CCustomBlurDialogBase::OnTimer(nIDEvent);
}
