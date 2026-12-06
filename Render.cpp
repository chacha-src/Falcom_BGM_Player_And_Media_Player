// Render.cpp : インプリメンテーション ファイル
//

#include "stdafx.h"
#include "ogg.h"
#include "OSVersion.h"
#include "Render.h"
#include "UpdateCheck.h"
#include "Graph.h"
#include "dsound.h"
#include "ZeroFol.h"
#include "oggDlg.h"
#include "PlayList.h"
#include "CImageBase.h"
#include "AudioUpscaler.h"
#include "XfadePlayback.h"
#include "AudioDevSync.h"
#include "VstMidiEngine.h"
#include "VstHostDlg.h"
#include "KpiV5ConfigStore.h"
#include "CEmu/cemu_mgr.h"
#include <mutex>
#include <mmdeviceapi.h>
#include <FunctionDiscoveryKeys_devpkey.h>
#include <CommDlg.h>
#include <ShlObj.h>
#include <mmsystem.h>
#include <wininet.h>
#include <time.h>

static void SerializeLogFont(const LOGFONT* lf, TCHAR* str, int maxLen)
{
	if (!lf || !str) return;
	_sntprintf(str, maxLen, _T("%s|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d"),
		lf->lfFaceName,
		lf->lfHeight,
		lf->lfWidth,
		lf->lfEscapement,
		lf->lfOrientation,
		lf->lfWeight,
		lf->lfItalic,
		lf->lfUnderline,
		lf->lfStrikeOut,
		lf->lfCharSet,
		lf->lfOutPrecision,
		lf->lfClipPrecision,
		lf->lfQuality,
		lf->lfPitchAndFamily);
}

static bool DeserializeLogFont(const TCHAR* str, LOGFONT* lf)
{
	if (!str || !lf || _tcslen(str) == 0) return false;
	if (_tcschr(str, '|') == NULL) {
		memset(lf, 0, sizeof(LOGFONT));
		_tcsncpy(lf->lfFaceName, str, LF_FACESIZE - 1);
		lf->lfFaceName[LF_FACESIZE - 1] = 0;
		return false;
	}
	memset(lf, 0, sizeof(LOGFONT));
	TCHAR faceName[LF_FACESIZE] = { 0 };
	int height = 0, width = 0, escapement = 0, orientation = 0, weight = 0;
	int italic = 0, underline = 0, strikeOut = 0, charSet = 0, outPrecision = 0, clipPrecision = 0, quality = 0, pitchAndFamily = 0;
	int parsed = _stscanf(str, _T("%[^|]|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d"),
		faceName, &height, &width, &escapement, &orientation, &weight,
		&italic, &underline, &strikeOut, &charSet, &outPrecision, &clipPrecision, &quality, &pitchAndFamily);
	if (parsed >= 1) {
		_tcsncpy(lf->lfFaceName, faceName, LF_FACESIZE - 1);
		lf->lfFaceName[LF_FACESIZE - 1] = 0;
	}
	if (parsed >= 14) {
		lf->lfHeight = height;
		lf->lfWidth = width;
		lf->lfEscapement = escapement;
		lf->lfOrientation = orientation;
		lf->lfWeight = weight;
		lf->lfItalic = (BYTE)italic;
		lf->lfUnderline = (BYTE)underline;
		lf->lfStrikeOut = (BYTE)strikeOut;
		lf->lfCharSet = (BYTE)charSet;
		lf->lfOutPrecision = (BYTE)outPrecision;
		lf->lfClipPrecision = (BYTE)clipPrecision;
		lf->lfQuality = (BYTE)quality;
		lf->lfPitchAndFamily = (BYTE)pitchAndFamily;
		return true;
	}
	return false;
}

extern IGraphBuilder *pGraphBuilder;
extern std::mutex cl2;
extern ULONG oldw;

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


extern save savedata;
CImageBase* renderbase;

namespace {

class CRdHelpDlg : public CDialog
{
public:
	enum { IDD = IDD_RD_HELP };
	explicit CRdHelpDlg(CWnd* pParent = nullptr) : CDialog(IDD, pParent) {}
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

static CRdHelpDlg* g_rdHelpDlg = nullptr;

BEGIN_MESSAGE_MAP(CRdHelpDlg, CDialog)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_CLOSE()
END_MESSAGE_MAP()

BOOL CRdHelpDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	CCC_ApplyWindowIconFromTemplate(this, IDD);
	ModifyStyleEx(0, WS_EX_DLGMODALFRAME, SWP_FRAMECHANGED);
	SetWindowText(LL14(
		L"レンダリング操作ガイド", L"Rendering Guide", L"Guide de rendu", L"Guida rendering",
		L"Guía de renderizado", L"렌더링 가이드", L"渲染指南", L"دليل العرض",
		L"Руководство рендеринга", L"Rendering-Anleitung", L"Guia de renderização", L"Rendergids",
		L"Przewodnik renderowania", L"Render kılavuzu"));
	if (CWnd* pOk = GetDlgItem(IDOK))
		pOk->SetWindowText(LL14(L"閉じる", L"Close", L"Fermer", L"Chiudi", L"Cerrar", L"닫기", L"关闭", L"إغلاق",
			L"Закрыть", L"Schließen", L"Fechar", L"Sluiten", L"Zamknij", L"Kapat"));
	return TRUE;
}

void CRdHelpDlg::OnOK() { DestroyWindow(); }
void CRdHelpDlg::OnCancel() { DestroyWindow(); }
void CRdHelpDlg::OnClose() { DestroyWindow(); }

void CRdHelpDlg::PostNcDestroy()
{
	CDialog::PostNcDestroy();
	if (g_rdHelpDlg == this)
		g_rdHelpDlg = nullptr;
	delete this;
}

BOOL CRdHelpDlg::OnEraseBkgnd(CDC* pDC)
{
	CRect rc; GetClientRect(&rc);
	pDC->FillSolidRect(rc, RGB(248, 248, 252));
	return TRUE;
}

void CRdHelpDlg::OnPaint()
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
	const int lh = max(14, tm.tmHeight + tm.tmExternalLeading + 1);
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

	int y = 6;
	const int L = 10;
	title(L, y, LL14(L"レンダリング操作ガイド", L"Rendering — Guide", L"Guide rendu", L"Guida rendering",
		L"Guía renderizado", L"렌더링 가이드", L"渲染指南", L"دليل العرض",
		L"Руководство рендеринга", L"Rendering-Guide", L"Guia renderização", L"Rendergids",
		L"Przewodnik renderowania", L"Render kılavuzu"));
	y += titleLh;
	muted(L, y, LL14(
		L"出力デバイス・バッファ・映像レンダラ・アクリルなど、再生まわりの総合設定です。詳細は各コントロールのツールチップも参照。",
		L"Global playback settings: device, buffer, video renderer, acrylic. See control tooltips for detail.",
		L"Réglages globaux: périphérique, tampon, rendu vidéo, acrylique. Voir aussi les info-bulles.",
		L"Impostazioni globali: dispositivo, buffer, renderer, acrilico. Vedi anche i tooltip.",
		L"Ajustes globales: dispositivo, búfer, renderizador, acrílico. Ver también tooltips.",
		L"출력 장치·버퍼·영상 렌더러·아크릴 등 재생 종합 설정입니다. 각 툴팁도 참고하세요.",
		L"播放综合设置：输出设备、缓冲、视频渲染器、亚克力等。各控件提示也有细节。",
		L"إعدادات التشغيل العامة: الجهاز والمخزن والعارض والأكريليك. راجع أيضاً التلميحات.",
		L"Общие настройки: устройство, буфер, рендерер, акрил. См. также подсказки.",
		L"Globale Einstellungen: Geraet, Puffer, Video-Renderer, Acryl. Auch Tooltips beachten.",
		L"Definições globais: dispositivo, buffer, renderer, acrílico. Veja também as dicas.",
		L"Globale instellingen: apparaat, buffer, renderer, acryl. Zie ook tooltips.",
		L"Ustawienia globalne: urządzenie, bufor, renderer, akryl. Zobacz też podpowiedzi.",
		L"Genel oynatma ayarları: aygıt, tampon, video, akrilik. İpuçlarına da bakın."));
	y += lh + 4;
	y = CCC_GdiHelpDrawSoftDemoPair(dc, L, y, rc.Width() - L * 2, min(140, max(112, rc.Height() / 5)),
		CCC_HELPDEMO_KGENERIC);


	title(L, y, LL14(L"音声出力", L"Audio output", L"Sortie audio", L"Uscita audio", L"Salida de audio", L"오디오 출력", L"音频输出", L"إخراج الصوت",
		L"Аудиовыход", L"Audioausgabe", L"Saída de áudio", L"Audio-uitvoer", L"Wyjście audio", L"Ses çıkışı"));
	y += titleLh;
	body(L, y, LL14(L"・再生デバイス …… DirectSound 出力先", L"· Playback device …… DirectSound output target", L"· Périphérique …… sortie DirectSound", L"· Dispositivo …… uscita DirectSound",
		L"· Dispositivo …… salida DirectSound", L"· 재생 장치 …… DirectSound 출력", L"· 播放设备 …… DirectSound 输出", L"· جهاز التشغيل …… مخرج DirectSound",
		L"· Устройство …… вывод DirectSound", L"· Wiedergabegeraet …… DirectSound-Ausgabe", L"· Dispositivo …… saída DirectSound", L"· Apparaat …… DirectSound-uitvoer",
		L"· Urządzenie …… wyjście DirectSound", L"· Oynatma aygıtı …… DirectSound çıkışı")); y += lh;
	body(L, y, LL14(L"・割込間隔 …… バッファ処理の割り込み。短すぎると音飛びの原因", L"· Interrupt interval …… buffer timing; too short may glitch", L"· Intervalle …… timing tampon; trop court = saccades", L"· Intervallo …… timing buffer; troppo corto = salti",
		L"· Intervalo …… temporización; muy corto = cortes", L"· 인터럽트 간격 …… 버퍼 타이밍. 너무 짧으면 끊김", L"· 中断间隔 …… 缓冲时序；过短可能跳音", L"· فاصل المقاطعة …… توقيت المخزن؛ القصير جداً يقطع",
		L"· Интервал …… тайминг буфера; слишком мало — сбои", L"· Interrupt …… Puffer-Timing; zu kurz = Aussetzer", L"· Intervalo …… timing do buffer; curto demais falha", L"· Interrupt …… buffertiming; te kort = haperingen",
		L"· Interwał …… timing bufora; za krótki = przeskoki", L"· Kesme aralığı …… tampon zamanlaması; çok kısa = atlama")); y += lh;
	body(L, y, LL14(L"・再生開始 …… リングへ積んだ実デコードだけを出す。FLAC等で頭が重ならない", L"· Playback start …… emit only decoded ring bytes; FLAC intro is not doubled", L"· Début …… uniquement les octets décodés; pas de double intro FLAC", L"· Avvio …… solo byte decodificati; intro FLAC non duplicata",
		L"· Inicio …… solo bytes decodificados; intro FLAC sin duplicar", L"· 재생 시작 …… 디코드된 링만 출력. FLAC 인트로 중복 없음", L"· 开始播放 …… 只输出已解码的环形数据，FLAC 开头不重叠", L"· بدء التشغيل …… إخراج المفكوك فقط؛ بدون تكرار مقدمة FLAC",
		L"· Старт …… только декодированное; начало FLAC не двоится", L"· Start …… nur dekodierte Ringdaten; FLAC-Intro nicht doppelt", L"· Início …… só bytes descodificados; intro FLAC sem duplicar", L"· Start …… alleen gedecodeerde ringbytes; FLAC-intro niet dubbel",
		L"· Start …… tylko zdekodowany pierścień; intro FLAC bez dubletu", L"· Başlangıç …… yalnızca çözülen halka; FLAC giriş çiftlenmez")); y += lh;
	body(L, y, LL14(L"・MAXサンプル／24・32bit／アップスケール …… 出力形式の上限と変換", L"· Max sample / 24·32bit / upscale …… output format limits", L"· Échant. max / 24·32 bits / upscale …… format de sortie", L"· Camp. max / 24·32 bit / upscale …… formato uscita",
		L"· Muestreo máx. / 24·32 bits / upscale …… formato", L"· MAX 샘플/24·32bit/업스케일 …… 출력 형식", L"· 最大采样/24·32bit/升频 …… 输出格式上限", L"· أقصى عينات/24·32بت/ترقية …… حدود الخرج",
		L"· Макс. частота / 24·32 бит / апскейл …… формат", L"· Max. Rate / 24·32 Bit / Upscale …… Ausgabeformat", L"· Taxa máx. / 24·32 bits / upscale …… formato", L"· Max. sample / 24·32 bit / upscale …… formaat",
		L"· Maks. próbk. / 24·32 bit / upscale …… format", L"· Maks. örnek / 24·32 bit / upscale …… çıkış biçimi")); y += lh + 4;

	title(L, y, LL14(L"映像 / UI", L"Video / UI", L"Vidéo / UI", L"Video / UI", L"Vídeo / UI", L"영상 / UI", L"视频 / UI", L"فيديو / واجهة",
		L"Видео / UI", L"Video / UI", L"Vídeo / UI", L"Video / UI", L"Wideo / UI", L"Video / UI"));
	y += titleLh;
	body(L, y, LL14(L"・EVR …… Vista以降の既定映像レンダラ（Indeo等はOFF推奨）", L"· EVR …… default video renderer on Vista+ (OFF for Indeo etc.)", L"· EVR …… rendu vidéo par défaut (Vista+; OFF pour Indeo)", L"· EVR …… renderer predefinito (Vista+; OFF per Indeo)",
		L"· EVR …… renderizador predeterminado (Vista+; OFF para Indeo)", L"· EVR …… Vista+ 기본 렌더러(Indeo 등은 OFF)", L"· EVR …… Vista+ 默认渲染器（Indeo 等建议关）", L"· EVR …… عارض افتراضي (Vista+؛ أوقف لـ Indeo)",
		L"· EVR …… рендерер по умолчанию (Vista+; выкл. для Indeo)", L"· EVR …… Standard-Renderer (Vista+; AUS bei Indeo)", L"· EVR …… renderer padrão (Vista+; OFF para Indeo)", L"· EVR …… standaardrenderer (Vista+; UIT voor Indeo)",
		L"· EVR …… domyślny renderer (Vista+; WYŁ. dla Indeo)", L"· EVR …… varsayılan renderer (Vista+; Indeo için KAPALI)")); y += lh;
	body(L, y, LL14(L"・デスクトップコンポジション …… Aero。OFFでも映像がきれいになる場合あり", L"· Desktop composition …… Aero; OFF may still look clean without EVR", L"· Composition bureau …… Aero; OFF peut rester net sans EVR", L"· Composizione …… Aero; OFF puo restare nitido senza EVR",
		L"· Composición …… Aero; OFF puede verse bien sin EVR", L"· 데스크톱 컴포지션 …… Aero. OFF여도 화질이 좋을 수 있음", L"· 桌面合成 …… Aero；关闭时无 EVR 也可能清晰", L"· تركيب سطح المكتب …… Aero؛ قد يبدو جيداً بدون EVR",
		L"· Композиция …… Aero; без неё видео может быть чётким", L"· Desktop-Komposition …… Aero; ohne sie oft trotzdem klar", L"· Composição …… Aero; OFF pode ficar nítido sem EVR", L"· Compositie …… Aero; UIT kan nog steeds scherp zijn",
		L"· Kompozycja …… Aero; WYŁ. też może wyglądać dobrze", L"· Masaüstü birleşimi …… Aero; KAPALI da net olabilir")); y += lh;
	body(L, y, LL14(L"・アクリルモード …… Win10以降の半透明ぼかし背景", L"· Acrylic mode …… translucent blurred background on Win10+", L"· Mode acrylique …… fond flou translucide (Win10+)", L"· Modalità acrilica …… sfondo sfocato (Win10+)",
		L"· Modo acrílico …… fondo borroso (Win10+)", L"· 아크릴 모드 …… Win10+ 반투명 흐림 배경", L"· 亚克力模式 …… Win10+ 半透明模糊背景", L"· وضع الأكريليك …… خلفية ضبابية (Win10+)",
		L"· Акрил …… полупрозрачный размытый фон (Win10+)", L"· Acryl …… transparenter Unschaerfe-Hintergrund (Win10+)", L"· Acrílico …… fundo desfocado (Win10+)", L"· Acryl …… doorzichtige wazige achtergrond (Win10+)",
		L"· Akryl …… półprzezroczyste rozmyte tło (Win10+)", L"· Akrilik …… yarı saydam bulanık arka plan (Win10+)")); y += lh + 4;

	const int gx = L, gy = y, gw = min(340, rc.Width() - L * 2), gh = lh * 2 + 12;
	dc.FillSolidRect(gx, gy, gw, gh, RGB(245, 246, 250));
	dc.FillSolidRect(gx + 4, gy + 6, 40, gh - 12, RGB(70, 140, 90));
	dc.FillSolidRect(gx + 52, gy + 6, 44, gh - 12, RGB(180, 140, 60));
	dc.FillSolidRect(gx + 104, gy + 6, 48, gh - 12, RGB(70, 110, 160));
	dc.FillSolidRect(gx + 160, gy + 6, 52, gh - 12, RGB(150, 70, 70));
	dc.SetTextColor(RGB(255, 255, 255));
	dc.TextOut(gx + 10, gy + 8, L"DS");
	dc.TextOut(gx + 58, gy + 8, L"Buf");
	dc.TextOut(gx + 112, gy + 8, L"EVR");
	dc.TextOut(gx + 168, gy + 8, L"Acrylic");
	dc.FrameRect(CRect(gx, gy, gx + gw, gy + gh), &frameBrush);
	y = gy + gh + 6;

	title(L, y, LL14(L"倍率 / その他", L"Scale / Other", L"Échelle / Autres", L"Scala / Altro", L"Escala / Otros", L"배율 / 기타", L"倍率 / 其他", L"المقياس / أخرى",
		L"Масштаб / Прочее", L"Skalierung / Sonstiges", L"Escala / Outros", L"Schaal / Overig", L"Skala / Inne", L"Ölçek / Diğer"));
	y += titleLh;
	body(L, y, LL14(L"・SPC / mp3 / kpi 倍率 …… プラグイン出力ゲイン（EQで割れ抑制）", L"· SPC / mp3 / kpi scales …… plugin gain (EQ helps avoid clipping)", L"· Échelles SPC / mp3 / kpi …… gain plugin (EQ anti-clip)", L"· Scale SPC / mp3 / kpi …… gain plugin (EQ anti-clip)",
		L"· Escalas SPC / mp3 / kpi …… ganancia (EQ anti-clip)", L"· SPC/mp3/kpi 배율 …… 플러그인 게인(EQ가 클리핑 완화)", L"· SPC/mp3/kpi 倍率 …… 插件增益（EQ 防削波）", L"· مقاييس SPC/mp3/kpi …… كسب المكوّن (EQ يمنع القص)",
		L"· Множители SPC/mp3/kpi …… усиление (EQ против клиппинга)", L"· SPC/mp3/kpi-Skalierung …… Plugin-Gain (EQ gegen Clipping)", L"· Escalas SPC/mp3/kpi …… ganho (EQ anti-clip)", L"· SPC/mp3/kpi-schalen …… plugingain (EQ tegen clipping)",
		L"· Skale SPC/mp3/kpi …… wzmocnienie (EQ przeciw przesterom)", L"· SPC/mp3/kpi ölçekleri …… eklenti kazancı (EQ kırpmayı azaltır)")); y += lh;
	body(L, y, LL14(L"・表示間隔／コード間隔／スペアナ …… 描画負荷と見た目の調整", L"· Display / chord / spectrum …… tune draw load and look", L"· Affichage / accords / spectre …… charge et rendu", L"· Display / accordi / spettro …… carico e aspetto",
		L"· Pantalla / acordes / espectro …… carga y aspecto", L"· 표시/코드/스펙 …… 그리기 부하와 모양 조정", L"· 显示/和弦/频谱 …… 调整绘制负载与外观", L"· العرض/الأكورد/الطيف …… ضبط الحمل والمظهر",
		L"· Дисплей / аккорды / спектр …… нагрузка и вид", L"· Anzeige / Akkorde / Spektrum …… Last und Optik", L"· Exibição / acordes / espectro …… carga e aspeto", L"· Weergave / akkoorden / spectrum …… belasting en uiterlijk",
		L"· Wyświetlanie / akordy / widmo …… obciążenie i wygląd", L"· Görüntü / akor / spektrum …… yük ve görünüm")); y += lh;
	body(L, y, LL14(L"・関連付け …… 音声に加え動画(avi/mp4/mkv/mov/webm等)とプレイリストも登録", L"· File association …… audio plus video (avi/mp4/mkv/mov/webm…) and playlists", L"· Association …… audio + vidéo (avi/mp4/mkv…) et playlists", L"· Associazione …… audio + video (avi/mp4/mkv…) e playlist",
		L"· Asociación …… audio + vídeo (avi/mp4/mkv…) y listas", L"· 파일 연결 …… 음성+동영상(avi/mp4/mkv 등)+재생목록", L"· 文件关联 …… 音频+视频(avi/mp4/mkv等)+播放列表", L"· ربط الملفات …… صوت+فيديو+قوائم",
		L"· Связь файлов …… аудио + видео (avi/mp4/mkv…) и плейлисты", L"· Dateizuordnung …… Audio + Video (avi/mp4/mkv…) und Playlists", L"· Associação …… áudio + vídeo (avi/mp4/mkv…) e playlists", L"· Koppeling …… audio + video (avi/mp4/mkv…) en playlists",
		L"· Powiązanie …… audio + wideo (avi/mp4/mkv…) i playlisty", L"· İlişkilendirme …… ses + video (avi/mp4/mkv…) ve listeler")); y += lh;
	body(L, y, LL14(
		L"・MIDI再生 …… KPI優先／VST優先／VSTホスト優先。ホストは事前保存したVSTホストプリセット（音色キャッシュ）で再生。明示DLLが空なら MIDI出力コンボの機器（未指定はWindows MIDIマッパー）。",
		L"· MIDI play …… Prefer KPI / VST / VST Host. Host uses a saved VST Host preset (tone cache). Empty DLL uses the MIDI out combo (default: Windows MIDI Mapper).",
		L"· MIDI …… KPI / VST / hote VST. L'hote utilise un preréglage enregistre. DLL vide = combo MIDI out (défaut: MIDI Mapper).",
		L"· MIDI …… KPI / VST / host VST. L'host usa un preset salvato. DLL vuota = combo MIDI out (predef.: MIDI Mapper).",
		L"· MIDI …… KPI / VST / host VST. El host usa un preset guardado. DLL vacia = combo MIDI out (predet.: MIDI Mapper).",
		L"· MIDI …… KPI / VST / VST 호스트. 호스트는 저장한 프리셋(음색 캐시)으로 재생. DLL이 비면 MIDI 출력 콤보(기본: MIDI Mapper).",
		L"· MIDI …… KPI / VST / VST主机。主机用已保存的预设（音色缓存）播放。DLL为空则用MIDI输出组合框（默认 Windows MIDI Mapper）。",
		L"· MIDI …… KPI / VST / مضيف VST. المضيف يستخدم إعدادًا محفوظًا. DLL فارغ = قائمة MIDI (الافتراضي: MIDI Mapper).",
		L"· MIDI …… KPI / VST / VST-хост. Хост играет сохранённым пресетом. Пустой DLL = комбо MIDI out (по умолч. MIDI Mapper).",
		L"· MIDI …… KPI / VST / VST-Host. Host nutzt gespeichertes Preset. Leere DLL = MIDI-Out-Combo (Standard: MIDI Mapper).",
		L"· MIDI …… KPI / VST / host VST. O host usa um preset gravado. DLL vazia = combo MIDI out (padrao: MIDI Mapper).",
		L"· MIDI …… KPI / VST / VST-host. Host speelt een opgeslagen preset. Lege DLL = MIDI-outcombo (standaard: MIDI Mapper).",
		L"· MIDI …… KPI / VST / host VST. Host uzywa zapisanego presetu. Pusty DLL = combo MIDI out (domyslnie MIDI Mapper).",
		L"· MIDI …… KPI / VST / VST host. Host kayitli on ayari kullanir. Bos DLL = MIDI çıkış combo (varsayilan: MIDI Mapper).")); y += lh;
	body(L, y, LL14(
		L"・自動アップデート …… 次回から尋ねない／はい・いいえ。確認ボタンは今すぐ公式ZIPを見る",
		L"· Auto-update …… Don't ask / Yes·No. Check button looks at the official ZIP now",
		L"· Mise a jour auto …… Ne plus demander / Oui·Non. Le bouton verifie le ZIP maintenant",
		L"· Aggiornamento auto …… Non chiedere / Si·No. Il pulsante controlla lo ZIP ora",
		L"· Actualizacion auto …… No preguntar / Si·No. El boton mira el ZIP ahora",
		L"· 자동 업데이트 …… 다음부터 묻지 않기/예·아니요. 확인 버튼은 지금 공식 ZIP을 봅니다",
		L"· 自动更新 …… 下次不再询问／是·否。确认按钮立即查看官方 ZIP",
		L"· تحديث تلقائي …… عدم السؤال / نعم·لا. الزر يتحقق من ZIP الآن",
		L"· Автообновление …… не спрашивать / Да·Нет. Кнопка сразу смотрит официальный ZIP",
		L"· Auto-Update …… Nicht fragen / Ja·Nein. Die Schaltflaeche prueft das ZIP jetzt",
		L"· Atualizacao auto …… Não perguntar / Sim·Nao. O botao verifica o ZIP agora",
		L"· Auto-update …… Niet vragen / Ja·Nee. De knop kijkt nu naar het ZIP",
		L"· Auto-aktualizacja …… Nie pytaj / Tak·Nie. Przycisk teraz sprawdza ZIP",
		L"· Otomatik guncelleme …… Bir daha sorma / Evet·Hayir. Dugme resmi ZIP'i simdi bakar")); y += lh;
	muted(L, y, LL14(
		L"OKで保存して閉じる。キャンセルは変更を破棄。各項目の細かい注意はツールチップにあります。",
		L"OK saves and closes. Cancel discards changes. Fine print is in the tooltips.",
		L"OK enregistre et ferme. Annuler annule. Détails dans les info-bulles.",
		L"OK salva e chiude. Annulla scarta. Dettagli nei tooltip.",
		L"OK guarda y cierra. Cancelar descarta. Detalles en tooltips.",
		L"OK는 저장 후 닫기. 취소는 변경 폐기. 세부 주의는 툴팁에 있습니다.",
		L"OK 保存并关闭。取消丢弃更改。细节见各提示。",
		L"موافق يحفظ ويغلق. إلغاء يتجاهل. التفاصيل في التلميحات.",
		L"OK сохраняет и закрывает. Отмена отбрасывает. Подробности в подсказках.",
		L"OK speichert und schliesst. Abbrechen verwirft. Details in Tooltips.",
		L"OK salva e fecha. Cancelar descarta. Detalhes nas dicas.",
		L"OK slaat op en sluit. Annuleren verwerpt. Details in tooltips.",
		L"OK zapisuje i zamyka. Anuluj odrzuca. Szczegóły w podpowiedziach.",
		L"Tamam kaydedip kapatır. İptal değişiklikleri atar. Ayrıntılar ipuçlarında."));

	dc.SelectObject(oldFont);
	CCC_GdiHelpEndPaint(hp);
}

} // namespace

static void ReleaseRenderGrassBackdrop(){
	if (!renderbase)
		return;
	CImageBase* p = renderbase;
	renderbase = NULL;
	if (p->GetSafeHwnd())
		p->DestroyWindow();
	else
		delete p;
}

static void SyncRenderGrassBackdrop(CRender* pRender);

extern int sek;
extern void DoEvent();
extern int wavbit_sample_Hz, wavchannel, wavsam_depth;
extern LPDIRECTSOUND8 m_ds;
extern LPDIRECTSOUNDBUFFER m_dsb1;
extern LPDIRECTSOUNDBUFFER8 m_dsb;
extern LPDIRECTSOUNDBUFFER m_p;

// mp3.h と同一（Render.cpp から mp3.h を include しない: CWread 内が ExtractI4 等に依存）
#define RENDER_DS_BUFSZ ((UINT)10240 * 6 / 2)
#define RENDER_DS_BUFNUM 5

static void RenderRecreateSecondarySound(COggDlg* og)
{
	if (!og || !og->m_hWnd || !m_ds)
		return;
	std::lock_guard<std::mutex> guard(cl2);
	ConfigurePlaybackOutputAndUpscaler();
	ResetAudioUpscalerPipeline();
	sek = 1;
	int dsTryRate = g_ds_pcm_rate;
	static const GUID GUID_SUBTYPE_PCM = { 0x00000001, 0x0000, 0x0010,{ 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

	WAVEFORMATEX wfx1;
	wfx1.wFormatTag = WAVE_FORMAT_PCM;
	wfx1.nChannels = (WORD)((g_ds_pcm_ch <= 2) ? g_ds_pcm_ch : 2);
	wfx1.nSamplesPerSec = dsTryRate;
	wfx1.wBitsPerSample = (WORD)g_ds_pcm_bits;
	wfx1.nBlockAlign = (WORD)(wfx1.nChannels * wfx1.wBitsPerSample / 8);
	wfx1.nAvgBytesPerSec = (DWORD)((DWORD)wfx1.nSamplesPerSec * (DWORD)wfx1.nBlockAlign);
	wfx1.cbSize = 0;

	DWORD targetSpeakers = (DWORD)DirectSoundChannelMaskForOutput(g_ds_pcm_ch, savedata.speaker_layout);
	WAVEFORMATEXTENSIBLE wfx = {};
	wfx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
	wfx.Format.nChannels = (WORD)g_ds_pcm_ch;
	wfx.Format.nSamplesPerSec = dsTryRate;
	wfx.Format.wBitsPerSample = (WORD)g_ds_pcm_bits;
	wfx.Format.nBlockAlign = (WORD)(wfx.Format.wBitsPerSample / 8 * wfx.Format.nChannels);
	wfx.Format.nAvgBytesPerSec = (DWORD)(wfx.Format.nSamplesPerSec * wfx.Format.nBlockAlign);
	wfx.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
	wfx.dwChannelMask = targetSpeakers;
	wfx.SubFormat = GUID_SUBTYPE_PCM;

	fade1 = 0;
	for (;;) {
		DSBUFFERDESC dsbd;
		ZeroMemory(&dsbd, sizeof(DSBUFFERDESC));
		dsbd.dwSize = sizeof(DSBUFFERDESC);
		dsbd.dwFlags = DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_LOCSOFTWARE | DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME;
		dsbd.dwBufferBytes = g_ds_buffer_bytes;
		wfx1.nSamplesPerSec = dsTryRate;
		wfx1.nAvgBytesPerSec = (DWORD)wfx1.nSamplesPerSec * (DWORD)wfx1.nBlockAlign;
		wfx.Format.nSamplesPerSec = dsTryRate;
		wfx.Format.nAvgBytesPerSec = (DWORD)(wfx.Format.nSamplesPerSec * wfx.Format.nBlockAlign);
		if (g_ds_pcm_ch > 2)
			dsbd.lpwfxFormat = (LPWAVEFORMATEX)&wfx;
		else
			dsbd.lpwfxFormat = &wfx1;

		og->ReleaseDXSound();
		if (og->WASAPIInit() == 0)
			og->init(og->m_hWnd, dsTryRate);
		HRESULT r = m_ds->CreateSoundBuffer(&dsbd, &m_dsb1, NULL);
		if (m_dsb1 == NULL || m_p == NULL) {
			dsTryRate -= 1000;
			if (dsTryRate <= 0) {
				og->ReleaseDXSound();
				if (og->WASAPIInit() == 0)
					og->init(og->m_hWnd, 44100);
				return;
			}
			wfx.Format.nSamplesPerSec = dsTryRate;
			wfx.Format.nAvgBytesPerSec = (DWORD)(wfx.Format.nSamplesPerSec * wfx.Format.nBlockAlign);
			wfx1.nSamplesPerSec = dsTryRate;
			wfx1.nAvgBytesPerSec = wfx1.nSamplesPerSec * wfx1.nBlockAlign;
			continue;
		}
		int i;
		for (i = 0; i < 10; i++) {
			r = m_dsb1->QueryInterface(IID_IDirectSoundBuffer8, (void**)&m_dsb);
			if (m_dsb == NULL) { DoEvent(); Sleep(100); continue; }
			break;
		}
		if (m_dsb == NULL)
			return;
		g_ds_pcm_rate = dsTryRate;
		{
			int srcBits = abs(wavsam_depth);
			if (wavsam_depth < 0)
				srcBits = 16;
			if (!(srcBits == 8 || srcBits == 16 || srcBits == 24 || srcBits == 32))
				srcBits = 16;
			g_audioUpscalerArr[XfDecSlot()].Configure(wavbit_sample_Hz, wavchannel, srcBits, g_ds_pcm_rate, g_ds_pcm_ch, g_ds_pcm_bits);
			g_pcm_upscale_active = g_audioUpscalerArr[XfDecSlot()].IsActive() ? 1 : 0;
		}
		g_audioUpscalerArr[XfDecSlot()].Reset();
		oldw = 0;
		m_dsb->Play(0, 0, DSBPLAY_LOOPING);
		return;
	}
}

void MpRecreatePlaybackOutput()
{
	extern COggDlg* og;
	RenderRecreateSecondarySound(og);
}

/////////////////////////////////////////////////////////////////////////////
// CRender ダイアログ

CRender* g_renderDlg = nullptr;

static DWORD WINAPI RenderUpdatePeekProc(LPVOID param)
{
	HWND h = (HWND)param;
	if (!h || !::IsWindow(h))
		return 0;
	__int64 sm = 0;
	const WPARAM newer = UpdateCheckIsNewerAvailable(&sm) ? 1 : 0;
	if (::IsWindow(h))
		::PostMessage(h, WM_APP_UPDATE_PEEK, newer, 0);
	return 0;
}

void CloseRenderIfOpen()
{
	if (g_renderDlg && ::IsWindow(g_renderDlg->GetSafeHwnd()))
		g_renderDlg->DestroyWindow();
}

IMPLEMENT_DYNAMIC(CRender, CCustomBlurDialogExBase)
CRender::CRender(CWnd* pParent /*=NULL*/)
	: CCustomBlurDialogExBase(CRender::IDD, pParent)
	, m_modeless(0)
	, m_acceptPos(0)
{
	//{{AFX_DATA_INIT(CRender)
		// メモ - ClassWizard はこの位置にマッピング用のマクロを追加または削除します。
	//}}AFX_DATA_INIT
}



void CRender::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogExBase::DoDataExchange(pDX);
	//{{AFX_DATA_MAP(CRender)
	DDX_Control(pDX, IDC_COMBO1, m_1);
	//}}AFX_DATA_MAP
	DDX_Control(pDX, IDC_RD_HELP, m_help);
	DDX_Control(pDX, IDC_CHECK1, m_evr);	DDX_Control(pDX, IDC_CHECK2, m_con);
	DDX_Control(pDX, IDC_CHECK3, m_a);
	DDX_Control(pDX, IDC_CHECK27, m_ffd);
	DDX_Control(pDX, IDCANCEL2, m_l);
	DDX_Control(pDX, IDC_CHECK30, m_vob);
	DDX_Control(pDX, IDC_CHECK31, m_haali);
	DDX_Control(pDX, IDC_CHECK32, m_spc2x);
	DDX_Control(pDX, IDC_CHECK33, m_spc4x);
	DDX_Control(pDX, IDC_CHECK34, m_spc8x);
	DDX_Control(pDX, IDC_CHECK35, m_spc1x);
	DDX_Control(pDX, IDC_CHECK36, m_spc16x);
	DDX_Control(pDX, IDC_CHECK40, m_mp31);
	DDX_Control(pDX, IDC_CHECK37, m_mp315);
	DDX_Control(pDX, IDC_CHECK38, m_mp32);
	DDX_Control(pDX, IDC_CHECK39, m_mp325);
	DDX_Control(pDX, IDC_CHECK41, m_mp33);
	DDX_Control(pDX, IDC_CHECK45, m_kpi10);
	DDX_Control(pDX, IDC_CHECK42, m_kpi15);
	DDX_Control(pDX, IDC_CHECK43, m_kpi20);
	DDX_Control(pDX, IDC_CHECK44, m_kpi25);
	DDX_Control(pDX, IDC_CHECK46, m_kpi30);
	DDX_Control(pDX, IDC_CHECK_WA1, m_wa1x);
	DDX_Control(pDX, IDC_CHECK_WA2, m_wa2x);
	DDX_Control(pDX, IDC_CHECK_WA3, m_wa3x);
	DDX_Control(pDX, IDC_CHECK_WA4, m_wa4x);
	DDX_Control(pDX, IDC_CHECK_WA5, m_wa5x);
	DDX_Control(pDX, IDC_CHECK_CE1, m_ce1x);
	DDX_Control(pDX, IDC_CHECK_CE2, m_ce2x);
	DDX_Control(pDX, IDC_CHECK_CE3, m_ce3x);
	DDX_Control(pDX, IDC_CHECK_CE4, m_ce4x);
	DDX_Control(pDX, IDC_CHECK_CE5, m_ce5x);
	DDX_Control(pDX, IDC_CHECK_CEMU_GIMIC, m_cemuGimic);
	DDX_Control(pDX, IDCANCEL3, m_kpi);
	DDX_Control(pDX, IDC_KPI_PLUGIN_DL, m_kpiPluginDl);
	DDX_Control(pDX, IDC_KPI_PLUGIN_RELOAD, m_kpiPluginReload);
	DDX_Control(pDX, ID_EmuDL, m_emuArcdataDl);
	DDX_Control(pDX, IDC_CHECK47, m_mp3orig);
	DDX_Control(pDX, IDC_CHECK48, m_audiost);
	DDX_Control(pDX, IDC_CHECK49, m_24);
	DDX_Control(pDX, IDC_CHECK50, m_m4a);
	DDX_Control(pDX, IDC_CHECK51, m_32bit);
	DDX_Control(pDX, IDC_SLIDER3, m_ms);
	DDX_Control(pDX, IDC_STATIC9, m_ms2);
	DDX_Control(pDX, IDC_SLIDER5, m_hyouji2);
	DDX_Control(pDX, IDC_STATIC10, m_hyouji3);
	DDX_Control(pDX, IDC_SLIDER_EQCODE, m_eqCode);
	DDX_Control(pDX, IDC_STATIC_EQCODE_MS, m_eqCodeMs);
	DDX_Control(pDX, IDC_COMBO2, m_soundlist);
	DDX_Control(pDX, IDC_COMBO_MICDEV, m_miclist);
	DDX_Control(pDX, IDC_COMBO_MICDEV_REFRESH, m_micRefresh);
	DDX_Control(pDX, IDC_STATIC_R_MIC, m_micLabel);
	DDX_Control(pDX, IDC_BUTTON1, m_ao);
	DDX_Control(pDX, IDC_COMBO3, m_Hz);
	DDX_Control(pDX, IDC_STATIC12, m_wup);
	DDX_Control(pDX, IDC_SLIDER6, w_wups);
	DDX_Control(pDX, IDC_CHECK52, m_speana);
	DDX_Control(pDX, IDC_COMBO4, m_speana_num);
	DDX_Control(pDX, IDC_CHECK_lrc, m_netlrc);
	DDX_Control(pDX, IDOK, m_okdummy);
	DDX_Control(pDX, IDCANCEL5, m_kanren);
	DDX_Control(pDX, IDCANCEL, m_canceldummy);
	DDX_Control(pDX, IDC_COMBO_LANG, m_comboLang);
	DDX_Control(pDX, IDC_CHECK_UPSCALE, m_upscale);
	DDX_Control(pDX, IDC_SLIDER_SURROUND, m_surround);
	DDX_Control(pDX, IDC_STATIC_SURROUND_VAL, m_surroundVal);
	DDX_Control(pDX, IDC_STATIC_R_SURROUND, m_surroundLabel);
	DDX_Control(pDX, IDC_MID_PREFER_KPI, m_midPreferKpi);
	DDX_Control(pDX, IDC_MID_PREFER_VST, m_midPreferVst);
	DDX_Control(pDX, IDC_MID_PREFER_HOST, m_midPreferHost);
	DDX_Control(pDX, IDC_VST_HOST_PRESET, m_vstHostPreset);
	DDX_Control(pDX, IDC_VST_MULTI_COMBO, m_vstMultiCombo);
	DDX_Control(pDX, IDC_VST_EXTRA_PATH, m_vstExtraPath);
	DDX_Control(pDX, IDC_VST_MULTI_DLL, m_vstMultiDll);
	DDX_Control(pDX, IDC_VST_GS_SF2, m_vstGsSf2);
	DDX_Control(pDX, IDC_VST_XG_SF2, m_vstXgSf2);
	DDX_Control(pDX, IDC_VST_EXTRA_BROWSE, m_vstExtraBrowse);
	DDX_Control(pDX, IDC_VST_MULTI_BROWSE, m_vstMultiBrowse);
	DDX_Control(pDX, IDC_VST_GS_SF2_BROWSE, m_vstGsSf2Browse);
	DDX_Control(pDX, IDC_VST_XG_SF2_BROWSE, m_vstXgSf2Browse);
	DDX_Control(pDX, IDC_VST_SCAN_NOW, m_vstScanNow);
	DDX_Control(pDX, IDC_COMBO_SPEAKER, m_speaker);
	DDX_Control(pDX, IDC_UPD_DONTASK, m_updDontAsk);
	DDX_Control(pDX, IDC_UPD_AUTO_YES, m_updAutoYes);
	DDX_Control(pDX, IDC_UPD_AUTO_NO, m_updAutoNo);
	DDX_Control(pDX, IDC_UPD_CHECKNOW, m_updCheckNow);
	DDX_Control(pDX, IDC_UPD_AVAIL, m_updAvail);
}



BEGIN_MESSAGE_MAP(CRender, CCustomBlurDialogExBase)
	//{{AFX_MSG_MAP(CRender)
	//}}AFX_MSG_MAP
	ON_BN_CLICKED(IDC_RD_HELP, OnBnClickedHelp)
	ON_WM_SIZE()
	ON_WM_DESTROY()
	ON_BN_CLICKED(IDCANCEL2, OnBnClickedCancel2)	ON_BN_CLICKED(IDC_CHECK32, Onspc2x)
	ON_BN_CLICKED(IDC_CHECK33, Onspc4x)
	ON_BN_CLICKED(IDC_CHECK34, Onspc8x)
	ON_BN_CLICKED(IDC_CHECK35, Onspc1x)
	ON_BN_CLICKED(IDC_CHECK36, Onspc16x)
	ON_BN_CLICKED(IDC_CHECK40, Onmp31)
	ON_BN_CLICKED(IDC_CHECK37, Onmp315)
	ON_BN_CLICKED(IDC_CHECK38, Onmp32)
	ON_BN_CLICKED(IDC_CHECK39, Onmp325)
	ON_BN_CLICKED(IDC_CHECK41, Onmp33)
	ON_BN_CLICKED(IDC_CHECK45, Onkpi10)
	ON_BN_CLICKED(IDC_CHECK42, Onkpi15)
	ON_BN_CLICKED(IDC_CHECK43, Onkpi20)
	ON_BN_CLICKED(IDC_CHECK44, Onkpi25)
	ON_BN_CLICKED(IDC_CHECK46, Onkpi30)
	ON_BN_CLICKED(IDC_CHECK_WA1, Onwa1x)
	ON_BN_CLICKED(IDC_CHECK_WA2, Onwa2x)
	ON_BN_CLICKED(IDC_CHECK_WA3, Onwa3x)
	ON_BN_CLICKED(IDC_CHECK_WA4, Onwa4x)
	ON_BN_CLICKED(IDC_CHECK_WA5, Onwa5x)
	ON_BN_CLICKED(IDC_CHECK_CE1, Once1x)
	ON_BN_CLICKED(IDC_CHECK_CE2, Once2x)
	ON_BN_CLICKED(IDC_CHECK_CE3, Once3x)
	ON_BN_CLICKED(IDC_CHECK_CE4, Once4x)
	ON_BN_CLICKED(IDC_CHECK_CE5, Once5x)
	ON_BN_CLICKED(IDC_CHECK_CEMU_GIMIC, OnCemuGimic)
	ON_BN_CLICKED(IDCANCEL3, Onkpi)
	ON_BN_CLICKED(IDC_KPI_PLUGIN_DL, OnKpiPluginDl)
	ON_BN_CLICKED(IDC_KPI_PLUGIN_RELOAD, OnKpiPluginReload)
	ON_BN_CLICKED(ID_EmuDL, OnEmuArcdataDl)
	ON_BN_CLICKED(IDC_FONT, OnFontMain)
	ON_BN_CLICKED(IDC_FONT2, OnFontList)
	ON_WM_CLOSE()
	ON_BN_CLICKED(IDOK, OnBnClickedOk)
	ON_BN_CLICKED(IDC_CHECK49, OnBnClicked24bit)
	ON_BN_CLICKED(IDC_CHECK50, OnBnClickedCheck50)
	ON_BN_CLICKED(IDCANCEL4, OnBnClickedCancel4)
	ON_WM_TIMER()
	ON_CBN_SELCHANGE(IDC_COMBO2, OnCbnSelchangeCombo2)
	ON_CBN_SELCHANGE(IDC_COMBO_MICDEV, OnCbnSelchangeMic)
	ON_BN_CLICKED(IDC_COMBO_MICDEV_REFRESH, OnMicDevRefresh)
	ON_BN_CLICKED(IDC_BUTTON1, OnBnClickedButton1)
	ON_CBN_SELCHANGE(IDC_COMBO3, OnCbnSelchangeCombo3)
	ON_CBN_SELCHANGE(IDC_COMBO_SPEAKER, OnCbnSelchangeSpeaker)
	ON_BN_CLICKED(IDC_CHECK_UPSCALE, OnBnClickedCheckUpscale)
	ON_BN_CLICKED(IDC_MID_PREFER_KPI, OnMidPreferKpi)
	ON_BN_CLICKED(IDC_MID_PREFER_VST, OnMidPreferVst)
	ON_BN_CLICKED(IDC_MID_PREFER_HOST, OnMidPreferHost)
	ON_CBN_SELCHANGE(IDC_VST_HOST_PRESET, OnVstHostPresetChange)
	ON_BN_CLICKED(IDC_VST_EXTRA_BROWSE, OnVstExtraBrowse)
	ON_BN_CLICKED(IDC_VST_MULTI_BROWSE, OnVstMultiBrowse)
	ON_BN_CLICKED(IDC_VST_GS_SF2_BROWSE, OnVstGsSf2Browse)
	ON_BN_CLICKED(IDC_VST_XG_SF2_BROWSE, OnVstXgSf2Browse)
	ON_EN_CHANGE(IDC_VST_MULTI_DLL, OnVstGsPathChange)
	ON_EN_CHANGE(IDC_VST_EXTRA_PATH, OnVstXgPathChange)
	ON_BN_CLICKED(IDC_VST_SCAN_NOW, OnVstScanNow)
	ON_BN_CLICKED(IDC_CHECK51, OnBnClicked32bit)
	ON_BN_CLICKED(IDC_CHECK3, OnBnClickedCheck3)
	ON_WM_CTLCOLOR()
	ON_WM_CREATE()
	ON_WM_MOVING()
	ON_WM_EXITSIZEMOVE()
	ON_WM_WINDOWPOSCHANGED()
	ON_BN_CLICKED(IDCANCEL, OnBnClickedCancel)
	ON_BN_CLICKED(IDC_CHECK52, OnBnClickedCheck52)
	ON_CBN_EDITCHANGE(IDC_COMBO4, OnCbnEditchangeCombo4)
	ON_CBN_SELCHANGE(IDC_COMBO4, OnCbnSelchangeCombo4)
	ON_BN_CLICKED(IDCANCEL5, OnBnClickedCancel5)
	ON_BN_CLICKED(IDC_UPD_DONTASK, OnUpdDontAsk)
	ON_BN_CLICKED(IDC_UPD_AUTO_YES, OnUpdAutoYes)
	ON_BN_CLICKED(IDC_UPD_AUTO_NO, OnUpdAutoNo)
	ON_BN_CLICKED(IDC_UPD_CHECKNOW, OnUpdCheckNow)
	ON_MESSAGE(WM_APP_UPDATE_PEEK, OnUpdatePeek)
	ON_MESSAGE(WM_APP_UPDATE_PREFS, OnUpdatePrefs)
	ON_WM_CONTEXTMENU()
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
// CRender メッセージ ハンドラ
CComboBox *sl;
GUID slg[200];
int slgc;
CString sls[200];
DWORD samp[] = { 11025, 12000, 22050, 24000, 44100, 48000, 96000, 192000, 384000, 768000, 1536000, 3072000 };
extern COggDlg* og;


BOOL CRender::OnInitDialog()
{
	// DDX 失敗時は UpdateData が例外を表示して FALSE。続けて未接続コントロールを触ると
	// 「引数が正しくありません」のあとクラッシュする。
	if (!CCustomBlurDialogExBase::OnInitDialog())
		return FALSE;
	if (!GetSafeHwnd() || !m_help.GetSafeHwnd())
		return TRUE;
	m_help.SetWindowText(L"?");
	m_help.SetFlat(TRUE);
	m_help.SetGradation(RGB(255, 245, 220), RGB(240, 210, 160), 0, TRUE);
	LayoutHelpBtn();

	m_bakSoundGuid = savedata.soundguid;	m_bakSoundCur = savedata.soundcur;
	m_bakSamples = savedata.samples;
	m_bakUpscale = savedata.upscale_enable;
	m_bakSurround = savedata.surround;
	m_bakSpeaker = savedata.speaker_layout;
	m_bakBit24 = savedata.bit24;
	m_bakBit32 = savedata.bit32;
	m_bakAero = savedata.aero;
	_tcscpy(m_bakFont1, savedata.font1);
	_tcscpy(m_bakFont2, savedata.font2);

	SetWindowText(LL14(L"レンダリング選択", L"Rendering Options", L"Options de rendu", L"Opzioni di rendering", L"Opciónes de renderizado", L"렌더링 옵션", L"渲染选项", L"خيارات العرض", L"Параметры рендеринга", L"Rendering-Optionen", L"Opções de renderização", L"Renderopties", L"Opcje renderowania", L"Render seçenekleri"));
	SetDlgItemText(IDOK, LL14(L"OK", L"OK", L"OK", L"OK", L"OK", L"확인", L"确定", L"موافق", L"OK", L"OK", L"OK", L"OK", L"OK", L"Tamam"));
	SetDlgItemText(IDCANCEL, LL14(L"キャンセル", L"Cancel", L"Annuler", L"Annulla", L"Cancelar", L"취소", L"取消", L"إلغاء", L"Отмена", L"Abbrechen", L"Cancelar", L"Annuleren", L"Anuluj", L"İptal"));
	SetDlgItemText(IDCANCEL2, LL14(L"DirectShowフィルタ一覧", L"DirectShow Filter List", L"Liste des filtres DirectShow", L"Elenco filtri DirectShow", L"Lista de filtros DirectShow", L"DirectShow 필터 목록", L"DirectShow 过滤器列表", L"قائمة مرشحات DirectShow", L"Список фильтров DirectShow", L"DirectShow-Filterliste", L"Lista de filtros DirectShow", L"DirectShow-filterlijst", L"Lista filtrów DirectShow", L"DirectShow Filtre Listesi"));
	SetDlgItemText(IDCANCEL3, LL14(L"プラグイン一覧", L"Plugins", L"Plugins", L"Plugin", L"Plugins", L"플러그인", L"插件", L"إضافات", L"Плагины", L"Plugins", L"Plugins", L"Plug-ins", L"Wtyczki", L"Eklentiler"));
	SetDlgItemText(IDC_KPI_PLUGIN_DL, LL14(L"KPIプラグインDL", L"Download KPI", L"Télécharger KPI", L"Scarica KPI", L"Descargar KPI", L"KPI 다운로드", L"下载 KPI", L"تنزيل KPI", L"Скачать KPI", L"KPI laden", L"Baixar KPI", L"KPI downloaden", L"Pobierz KPI", L"KPI indir"));
	SetDlgItemText(IDC_KPI_PLUGIN_RELOAD, LL14(L"プラグイン再読込", L"Reload plugins", L"Relire plugins", L"Ricarica plugin", L"Recargar plugins", L"플러그인 다시 읽기", L"重新加载插件", L"إعادة الإضافات", L"Перечитать плагины", L"Plugins neu laden", L"Recarregar plugins", L"Plugins herladen", L"Wczytaj wtyczki", L"Eklentileri yeniden"));
	SetDlgItemText(ID_EmuDL, LL14(L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL", L"Emu Xml DL"));
	SetDlgItemText(IDCANCEL5, LL14(L"関連付け", L"File Association", L"Association de fichiers", L"Associazione file", L"Asociación de archivos", L"파일 연결", L"文件关联", L"ربط الملفات", L"Связь файлов", L"Dateizuordnung", L"Associação de ficheiros", L"Bestandskoppeling", L"Powiazanie plików", L"Dosya ilişkilendirme"));
	SetDlgItemText(IDC_UPD_DONTASK, LL14(L"次回から尋ねない", L"Don't ask again", L"Ne plus demander", L"Non chiedere piu", L"No preguntar mas", L"다음부터 묻지 않기", L"下次不再询问", L"عدم السؤال لاحقاً", L"Больше не спрашивать", L"Nicht mehr fragen", L"Não perguntar mais", L"Niet meer vragen", L"Nie pytaj wiecej", L"Bir daha sorma"));
	SetDlgItemText(IDC_UPD_AUTO_YES, LL14(L"はい", L"Yes", L"Oui", L"Si", L"Si", L"예", L"是", L"نعم", L"Да", L"Ja", L"Sim", L"Ja", L"Tak", L"Evet"));
	SetDlgItemText(IDC_UPD_AUTO_NO, LL14(L"いいえ", L"No", L"Non", L"No", L"No", L"아니요", L"否", L"لا", L"Нет", L"Nein", L"Nao", L"Nee", L"Nie", L"Hayir"));
	SetDlgItemText(IDC_UPD_CHECKNOW, LL14(L"アップデート確認", L"Check for update", L"Verifier la mise a jour", L"Controlla aggiornamento", L"Comprobar actualizacion", L"업데이트 확인", L"检查更新", L"تحقق من التحديث", L"Проверить обновление", L"Update pruefen", L"Verificar atualizacao", L"Update controleren", L"Sprawdz aktualizacje", L"Guncelleme denetle"));
	OnUpdatePrefs(0, 0);
	SetDlgItemText(IDC_CHECK1, LL14(L"デフォルトでEVR使用(Vista以降)", L"Default EVR use (Vista+)", L"EVR par défaut (Vista+)", L"Uso EVR predefinito (Vista+)", L"Uso EVR predeterminado (Vista+)", L"기본 EVR 사용(Vista+)", L"默认使用 EVR（Vista+）", L"استخدام EVR افتراضي (Vista+)", L"Использовать EVR по умолчанию (Vista+)", L"EVR standardmäßig (Vista+)", L"Usar EVR por defeito (Vista+)", L"Standaard EVR (Vista+)", L"Domyślne EVR (Vista+)", L"Varsayılan EVR kullan (Vista+)"));
	SetDlgItemText(IDC_CHECK2, LL14(L"デスクトップコンポジションを使用する", L"Use desktop composition", L"Utiliser la composition du bureau", L"Usa composizione desktop", L"Usar composición de escritorio", L"데스크톱 컴포지션 사용", L"使用桌面合成", L"استخدام تركيب سطح المكتب", L"Использовать композицию рабочего стола", L"Desktop-Komposition verwenden", L"Usar composição do ambiente de trabalho", L"Bureaubladcompositie gebruiken", L"Użyj kompozycji pulpitu", L"Masaüstü birleşimini kullan"));
	SetDlgItemText(IDC_CHECK3, LL14(L"アクリルモードを使用する", L"Use acrylic mode", L"Utiliser le mode acrylique", L"Usa modalità acrilica", L"Usar modo acrílico", L"아크릴 모드 사용", L"使用亚克力模式", L"استخدام وضع الأكريليك", L"Использовать акриловый режим", L"Akrylmodus verwenden", L"Usar modo acrílico", L"Acrylmodus gebruiken", L"Użyj trybu akrylowego", L"Akrilik modu kullan"));
	SetDlgItemText(IDC_CHECK27, LL14(L"ffdshow使用", L"Use ffdshow", L"Utiliser ffdshow", L"Usa ffdshow", L"Usar ffdshow", L"ffdshow 사용", L"使用 ffdshow", L"استخدام ffdshow", L"Использовать ffdshow", L"ffdshow verwenden", L"Usar ffdshow", L"ffdshow gebruiken", L"Użyj ffdshow", L"ffdshow kullan"));
	SetDlgItemText(IDC_CHECK30, LL14(L"vobやdatはHaaliスキップ対応とする", L"vob/dat skip Haali by default", L"vob/dat ignorer Haali par défaut", L"vob/dat salta Haali per default", L"vob/dat omitir Haali por defecto", L"vob/dat 기본 Haali 건너뛰기", L"vob/dat 默认跳过 Haali", L"تخطي Haali لـ vob/dat افتراضيًا", L"vob/dat пропускать Haali по умолчанию", L"vob/dat Haali standardmäßig überspringen", L"vob/dat omitir Haali por defeito", L"vob/dat standaard Haali overslaan", L"vob/dat domyślnie pomiń Haali", L"vob/dat varsayılan Haali atla"));
	SetDlgItemText(IDC_CHECK31, LL14(L"Haaliを使用しない", L"Do not use Haali", L"Ne pas utiliser Haali", L"Non usare Haali", L"No usar Haali", L"Haali 사용 안 함", L"不使用 Haali", L"عدم استخدام Haali", L"Не использовать Haali", L"Haali nicht verwenden", L"Não usar Haali", L"Haali niet gebruiken", L"Nie używaj Haali", L"Haali kullanma"));
	SetDlgItemText(IDC_CHECK47, LL14(L"mp3 オリジナルデコーダを使う", L"Use original mp3 decoder", L"Utiliser le décodeur mp3 d'origine", L"Usa decoder mp3 originale", L"Usar decodificador mp3 original", L"원본 mp3 디코더 사용", L"使用原始 mp3 解码器", L"استخدام وحدة فك ترميز mp3 الأصلية", L"Использовать оригинальный декодер mp3", L"Originalen MP3-Decoder verwenden", L"Usar descodificador mp3 original", L"Originele mp3-decoder gebruiken", L"Użyj oryginalnego dekodera mp3", L"Orijinal mp3 çözücü kullan"));
	SetDlgItemText(IDC_CHECK48, LL14(L"複数音声の動画の時は音声選択画面を出す", L"Show audio selection for multi-audio video", L"Afficher la sélection audio pour vidéo multi-audio", L"Mostra selezione audio per video multi-audio", L"Mostrar selección de audio para vídeo multi-audio", L"다중 오디오 동영상 재생 시 오디오 선택 화면 표시", L"多音轨视频时显示音频选择", L"عرض اختيار الصوت للفيديو متعدد الصوت", L"Показывать выбор аудио для мультиаудио видео", L"Tonauswahl bei Multi-Audio-Video anzeigen", L"Mostrar seleção de áudio para vídeo multi-áudio", L"Audio-selectie tonen voor multi-audiovideo", L"Pokaż wybór dźwięku dla wideo wielodźwiękowego", L"Çoklu sesli videoda ses seçimini göster"));
	SetDlgItemText(IDC_CHECK49, LL14(L"24bit使用", L"Use 24bit", L"Utiliser 24 bits", L"Usa 24 bit", L"Usar 24 bits", L"24bit 사용", L"使用 24 位", L"استخدام 24 بت", L"Использовать 24 бит", L"24 Bit verwenden", L"Usar 24 bits", L"24 bit gebruiken", L"Użyj 24 bitów", L"24 bit kullan"));
	SetDlgItemText(IDC_CHECK50, LL14(L"m4aを内蔵エンジンで演奏する", L"Play m4a with built-in engine", L"Lire m4a avec moteur intégré", L"Riproduci m4a con motore integrato", L"Reproducir m4a con motor integrado", L"내장 엔진으로 m4a 재생", L"使用内置引擎播放 m4a", L"تشغيل m4a بمحرك مدمج", L"Воспроизводить m4a встроенным движком", L"m4a mit integrierter Engine abspielen", L"Reproduzir m4a com motor integrado", L"m4a afspelen met ingebouwde engine", L"Odtwarzaj m4a wbudowanym silnikiem", L"Yerleşik motorla m4a çal"));
	SetDlgItemText(IDC_CHECK51, LL14(L"32bit使用", L"Use 32bit", L"Utiliser 32 bits", L"Usa 32 bit", L"Usar 32 bits", L"32bit 사용", L"使用 32 位", L"استخدام 32 بت", L"Использовать 32 бит", L"32 Bit verwenden", L"Usar 32 bits", L"32 bit gebruiken", L"Użyj 32 bitów", L"32 bit kullan"));
	SetDlgItemText(IDC_CHECK52, LL14(L"スペアナのモード切り替える", L"Switch spectrum analyzer mode", L"Changer le mode analyseur de spectre", L"Cambia modalità analizzatore di spettro", L"Cambiar modo del analizador de espectro", L"스펙트럼 분석기 모드 전환", L"切换频谱分析仪模式", L"تبديل وضع محلل الطيف", L"Переключить режим анализатора спектра", L"Spektrumanalysator-Modus wechseln", L"Mudar modo do analisador de espetro", L"Modus spectrumanalyser wijzigen", L"Przełącz tryb analizatora widma", L"Spektrum analizörü modunu değiştir"));
	SetDlgItemText(IDC_CHECK_lrc, LL14(L"lrcをネットから取得する(LRCLib/NetEase等による)", L"Fetch lrc from network (LRCLib/NetEase etc.)", L"Récupérer les paroles depuis le réseau (LRCLib/NetEase etc.)", L"Recupera lrc da rete (LRCLib/NetEase ecc.)", L"Obtener lrc de la red (LRCLib/NetEase etc.)", L"네트워크에서 lrc 가져오기 (LRCLib/NetEase 등)", L"从网络获取 lrc（LRCLib/NetEase 等）", L"جلب lrc من الشبكة (LRCLib/NetEase إلخ)", L"Загружать lrc из сети (LRCLib/NetEase и т.д.)", L"Lrc aus dem Netz laden (LRCLib/NetEase usw.)", L"Obter lrc da rede (LRCLib/NetEase etc.)", L"Lrc ophalen van netwerk (LRCLib/NetEase etc.)", L"Pobierz lrc z sieci (LRCLib/NetEase itp.)", L"Ağdan lrc al (LRCLib/NetEase vb.)"));
	SetDlgItemText(IDC_BUTTON1, LL14(L"碧の軌跡用t_bgm._dt", L"t_bgm._dt for Ao no Kiseki", L"t_bgm._dt pour Ao no Kiseki", L"t_bgm._dt per Ao no Kiseki", L"t_bgm._dt para Ao no Kiseki", L"아오의 궤적용 t_bgm._dt", L"碧之轨迹用 t_bgm._dt", L"t_bgm._dt لـ Ao no Kiseki", L"t_bgm._dt для Ao no Kiseki", L"t_bgm._dt für Ao no Kiseki", L"t_bgm._dt para Ao no Kiseki", L"t_bgm._dt voor Ao no Kiseki", L"t_bgm._dt dla Ao no Kiseki", L"Ao no Kiseki için t_bgm._dt"));
	SetDlgItemText(IDC_FONT, LL14(L"メイン用フォント", L"Main font", L"Police principale", L"Carattere principale", L"Fuente principal", L"메인 글꼴", L"主字体", L"الخط الرئيسي", L"Основной шрифт", L"Hauptschriftart", L"Fonte principal", L"Hoofdlettertype", L"Czcionka główna", L"Ana yazı tipi"));
	SetDlgItemText(IDC_FONT2, LL14(L"リスト用フォント", L"List font", L"Police liste", L"Carattere lista", L"Fuente de lista", L"목록 글꼴", L"列表字体", L"خط القائمة", L"Шрифт списка", L"Listenschriftart", L"Fonte da lista", L"Lijstlettertype", L"Czcionka listy", L"Liste yazı tipi"));
	SetDlgItemText(IDC_STATIC_LANG, LL14(L"言語", L"Language", L"Langue", L"Lingua", L"Idioma", L"언어", L"语言", L"اللغة", L"Язык", L"Sprache", L"Idioma", L"Taal", L"Język", L"Dil"));
	SetDlgItemText(IDC_STATIC_R_BUF, LL14(L"割込間隔", L"Interrupt interval", L"Intervalle d'interruption", L"Intervallo di interruzione", L"Intervalo de interrupción", L"인터럽트 간격", L"中断间隔", L"فاصل المقاطعة", L"Интервал прерывания", L"Interrupt-Intervall", L"Intervalo de interrupção", L"Interrupt-interval", L"Interwał przerwania", L"Kesme aralığı"));
	SetDlgItemText(IDC_STATIC_R_MP3, LL14(L"mp3音量", L"mp3 volume", L"Volume mp3", L"Volume mp3", L"Volumen mp3", L"mp3 볼륨", L"mp3 音量", L"حجم mp3", L"Громкость mp3", L"MP3-Lautstärke", L"Volume mp3", L"mp3-volume", L"Głośność mp3", L"mp3 sesi"));
	SetDlgItemText(IDC_STATIC_R_KPI, LL14(L"その他のkpi", L"Other kpi", L"Autres kpi", L"Altri kpi", L"Otros kpi", L"기타 kpi", L"其他 kpi", L"kpi أخرى", L"Другие kpi", L"Andere kpi", L"Outros kpi", L"Andere kpi", L"Inne kpi", L"Diğer kpi"));
	SetDlgItemText(IDC_STATIC_R_WINAMP, LL14(L"Winamp/XMPlay/AIMPプラグイン", L"Winamp/XMPlay/AIMP plugin", L"Plugin Winamp/XMPlay/AIMP", L"Plugin Winamp/XMPlay/AIMP", L"Complemento Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP 플러그인", L"Winamp/XMPlay/AIMP 插件", L"إضافة Winamp/XMPlay/AIMP", L"Плагин Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP-Plugin", L"Plugin Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP-plug-in", L"Wtyczka Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP eklentisi"));
	SetDlgItemText(IDC_STATIC_R_CEMUVOL, LL14(L"CEmu音量", L"CEmu volume", L"Volume CEmu", L"Volume CEmu", L"Volumen CEmu", L"CEmu 볼륨", L"CEmu 音量", L"حجم CEmu", L"Громкость CEmu", L"CEmu-Lautstärke", L"Volume CEmu", L"CEmu-volume", L"Głośność CEmu", L"CEmu sesi"));
	SetDlgItemText(IDC_STATIC_R_DISP, LL14(L"表示間隔", L"Display interval", L"Intervalle d'affichage", L"Intervallo display", L"Intervalo de pantalla", L"표시 간격", L"显示间隔", L"فاصل العرض", L"Интервал отображения", L"Anzeigeintervall", L"Intervalo de exibição", L"Weergave-interval", L"Interwał wyświetlania", L"Görüntüleme aralığı"));
	SetDlgItemText(IDC_STATIC_R_CODE, LL14(L"コード間隔", L"Chord interval", L"Intervalle accords", L"Intervallo accordi", L"Intervalo de acordes", L"코드 간격", L"和弦间隔", L"فاصل الأكورد", L"Интервал аккордов", L"Akkordintervall", L"Intervalo de acordes", L"Akkoordinterval", L"Interwał akordów", L"Akor aralığı"));
	SetDlgItemText(IDC_STATIC_R_DEV, LL14(L"再生デバイス", L"Playback device", L"Périphérique lecture", L"Dispositivo riproduzione", L"Dispositivo reproducción", L"재생 장치", L"播放设备", L"جهاز التشغيل", L"Устройство воспроизведения", L"Wiedergabegerät", L"Dispositivo reprodução", L"Afspeelapparaat", L"Urządzenie odtwarzania", L"Oynatma cihazı"));
	SetDlgItemText(IDC_STATIC_R_MIC, LL14(L"マイク(録音)", L"Microphone (record)", L"Micro (enregistrement)", L"Microfono (registrazione)", L"Microfono (grabacion)", L"마이크(녹음)", L"麦克风(录音)", L"ميكروفون (تسجيل)", L"Микрофон (запись)", L"Mikrofon (Aufnahme)", L"Microfone (gravacao)", L"Microfoon (opname)", L"Mikrofon (nagrywanie)", L"Mikrofon (kayit)"));
	SetDlgItemText(IDC_STATIC_R_SAMP, LL14(L"MAXサンプルレート：", L"MAX sample rate:", L"Freq. échantillonnage max:", L"Freq. campionamento max:", L"Frec. muestreo máx.:", L"최대 샘플레이트:", L"最大采样率：", L"معدل العينات الأقصى:", L"Макс. частота дискретизации:", L"Max. Abtastrate:", L"Taxa amostragem máx.:", L"Max. samplefrequentie:", L"Maks. częstotliwość:", L"Maks. örnekleme oranı:"));
	SetDlgItemText(IDC_STATIC_R_SPEANA, LL14(L"スペアナ倍率", L"Spectrum scale", L"Échelle spectre", L"Scala spettro", L"Escala espectro", L"스펙트럼 배율", L"频谱倍率", L"مقياس الطيف", L"Масштаб спектра", L"Spektrumskala", L"Escala espectro", L"Spectrumschaal", L"Skala widma", L"Spektrum ölçeği"));
	SetDlgItemText(IDC_STATIC_R_SPC, LL14(L".SPC,.HES音量(kpi)", L".SPC,.HES volume(kpi)", L"Volume .SPC,.HES (kpi)", L"Volume .SPC,.HES (kpi)", L"Volumen .SPC,.HES (kpi)", L".SPC,.HES 볼륨(kpi)", L".SPC,.HES 音量(kpi)", L"حجم .SPC,.HES (kpi)", L"Громкость .SPC,.HES (kpi)", L".SPC,.HES-Lautstärke (kpi)", L"Volume .SPC,.HES (kpi)", L".SPC,.HES-volume (kpi)", L"Głośność .SPC,.HES (kpi)", L".SPC,.HES sesi (kpi)"));
	SetDlgItemText(IDC_STATIC_R_BIT, LL14(L"演奏bit深度：", L"Playback bits:", L"Bits lecture:", L"Bit riproduzione:", L"Bits reproducción:", L"재생 비트:", L"播放位深：", L"بت التشغيل:", L"Битность воспроизведения:", L"Wiedergabe-Bits:", L"Bits reprodução:", L"Afspeelbits:", L"Bity odtwarzania:", L"Oynatma bitleri:"));
	SetDlgItemText(IDC_STATIC_R_SPEAKER, LL14(L"出力チャンネル", L"Output channels", L"Canaux de sortie", L"Canali di uscita", L"Canales de salida", L"출력 채널", L"输出声道", L"قنوات الإخراج", L"Выходные каналы", L"Ausgabekanäle", L"Canais de saída", L"Uitgangskanalen", L"Kanały wyjściowe", L"Çıkış kanalları"));
	SetDlgItemText(IDC_CHECK_UPSCALE, LL14(L"アップスケール出力", L"Upscale output", L"Sortie upscalée", L"Upscaling in uscita", L"Salida con upscaling", L"업스케일 출력", L"升频输出", L"تحسين الدقة للإخراج", L"Апскейл вывода", L"Upscale-Ausgabe", L"Saída com upscaling", L"Upscale uitvoer", L"Wyjście upscaling", L"Yükseltmeli çıkış"));
	SetDlgItemText(IDC_STATIC12, LL14(L"倍", L"x", L"x", L"x", L"x", L"x", L"倍", L"x", L"x", L"x", L"x", L"x", L"x", L"x"));
	// SPC volume checkboxes (x1, x2, x4, x8, x16)
	SetDlgItemText(IDC_CHECK35, LL14(L"等倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x"));
	SetDlgItemText(IDC_CHECK32, LL14(L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x"));
	SetDlgItemText(IDC_CHECK33, LL14(L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x"));
	SetDlgItemText(IDC_CHECK34, LL14(L"8倍", L"8x", L"8x", L"8x", L"8x", L"8x", L"8倍", L"8x", L"8x", L"8x", L"8x", L"8x", L"8x", L"8x"));
	SetDlgItemText(IDC_CHECK36, LL14(L"16倍", L"16x", L"16x", L"16x", L"16x", L"16x", L"16倍", L"16x", L"16x", L"16x", L"16x", L"16x", L"16x", L"16x"));
	// MP3 volume checkboxes (1x, 1.5x, 2x, 2.5x, 3x)
	SetDlgItemText(IDC_CHECK40, LL14(L"等倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x"));
	SetDlgItemText(IDC_CHECK37, LL14(L"1.5倍", L"1.5x", L"1,5x", L"1,5x", L"1,5x", L"1.5x", L"1.5倍", L"1.5x", L"1,5x", L"1,5x", L"1,5x", L"1,5x", L"1,5x", L"1.5x"));
	SetDlgItemText(IDC_CHECK38, LL14(L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x"));
	SetDlgItemText(IDC_CHECK39, LL14(L"2.5倍", L"2.5x", L"2,5x", L"2,5x", L"2,5x", L"2.5x", L"2.5倍", L"2.5x", L"2,5x", L"2,5x", L"2,5x", L"2,5x", L"2,5x", L"2.5x"));
	SetDlgItemText(IDC_CHECK41, LL14(L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x"));
	// KPI volume checkboxes (1x, 2x, 3x, 4x, 5x)
	SetDlgItemText(IDC_CHECK45, LL14(L"等倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x"));
	SetDlgItemText(IDC_CHECK42, LL14(L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x"));
	SetDlgItemText(IDC_CHECK43, LL14(L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x"));
	SetDlgItemText(IDC_CHECK44, LL14(L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x"));
	SetDlgItemText(IDC_CHECK46, LL14(L"5倍", L"5x", L"5x", L"5x", L"5x", L"5x", L"5倍", L"5x", L"5x", L"5x", L"5x", L"5x", L"5x", L"5x"));
	SetDlgItemText(IDC_CHECK_WA1, LL14(L"等倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x"));
	SetDlgItemText(IDC_CHECK_WA2, LL14(L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x"));
	SetDlgItemText(IDC_CHECK_WA3, LL14(L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x"));
	SetDlgItemText(IDC_CHECK_WA4, LL14(L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x"));
	SetDlgItemText(IDC_CHECK_WA5, LL14(L"5倍", L"5x", L"5x", L"5x", L"5x", L"5x", L"5倍", L"5x", L"5x", L"5x", L"5x", L"5x", L"5x", L"5x"));
	SetDlgItemText(IDC_CHECK_CE1, LL14(L"等倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1倍", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x", L"1x"));
	SetDlgItemText(IDC_CHECK_CE2, LL14(L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2倍", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x", L"2x"));
	SetDlgItemText(IDC_CHECK_CE3, LL14(L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3倍", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x", L"3x"));
	SetDlgItemText(IDC_CHECK_CE4, LL14(L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4倍", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x", L"4x"));
	SetDlgItemText(IDC_CHECK_CE5, LL14(L"5倍", L"5x", L"5x", L"5x", L"5x", L"5x", L"5倍", L"5x", L"5x", L"5x", L"5x", L"5x", L"5x", L"5x"));
	m_comboLang.AddString(LL14(L"日本語", L"Japanese", L"Japonais", L"Giapponese", L"Japonés", L"일본어", L"日语", L"اليابانية", L"Японский", L"Japanisch", L"Japonês", L"Japans", L"Japoński", L"Japonca"));
	m_comboLang.AddString(L"English");
	m_comboLang.AddString(L"Français");
	m_comboLang.AddString(L"Italiano");
	m_comboLang.AddString(L"Español");
	m_comboLang.AddString(L"한국어");
	m_comboLang.AddString(L"中文");
	m_comboLang.AddString(L"العربية");
	m_comboLang.AddString(L"Русский");
	m_comboLang.AddString(L"Deutsch");
	m_comboLang.AddString(L"Português");
	m_comboLang.AddString(L"Nederlands");
	m_comboLang.AddString(L"Polski");
	m_comboLang.AddString(L"Türkçe");
	m_comboLang.SetCurSel(savedata.lang >= 0 && savedata.lang <= 13 ? savedata.lang : 0);
	OSVERSIONINFO in; ZeroMemory(&in, sizeof(in)); in.dwOSVersionInfoSize = sizeof(OSVERSIONINFO); GetVersionEx(&in);
	if (in.dwMajorVersion <= 5)
		m_1.AddString(LL14(L"デフォルト", L"Default", L"Par défaut", L"Predefinito", L"Predeterminado", L"기본값", L"默认", L"افتراضي", L"По умолчанию", L"Standard", L"Predefinição", L"Standaard", L"Domyślny", L"Varsayılan"));
	else
		m_1.AddString(LL14(L"デフォルト(普通/EVR)", L"Default (normal/EVR)", L"Par défaut (normal/EVR)", L"Predefinito (normale/EVR)", L"Predeterminado (normal/EVR)", L"기본값(일반/EVR)", L"默认（普通/EVR）", L"افتراضي (عادي/EVR)", L"По умолчанию (обычный/EVR)", L"Standard (normal/EVR)", L"Padrão (normal/EVR)", L"Standaard (normaal/EVR)", L"Domyślny (normalny/EVR)", L"Varsayılan (normal/EVR)"));
	m_1.AddString(L"VMR7");
	m_1.AddString(L"VMR9");
	m_1.SetCurSel(savedata.render);
	switch (savedata.spc) {
	case 1:m_spc1x.SetCheck(TRUE); break;
	case 2:m_spc2x.SetCheck(TRUE); break;
	case 4:m_spc4x.SetCheck(TRUE); break;
	case 8:m_spc8x.SetCheck(TRUE); break;
	case 16:m_spc16x.SetCheck(TRUE); break;
	}
	switch (savedata.mp3) {
	case 1:m_mp31.SetCheck(TRUE); break;
	case 2:m_mp315.SetCheck(TRUE); break;
	case 3:m_mp32.SetCheck(TRUE); break;
	case 4:m_mp325.SetCheck(TRUE); break;
	case 5:m_mp33.SetCheck(TRUE); break;
	}
	switch (savedata.kpivol) {
	case 1:m_kpi10.SetCheck(TRUE); break;
	case 2:m_kpi15.SetCheck(TRUE); break;
	case 3:m_kpi20.SetCheck(TRUE); break;
	case 4:m_kpi25.SetCheck(TRUE); break;
	case 5:m_kpi30.SetCheck(TRUE); break;
	}
	ApplyWinampVolChecks(savedata.winampvol);
	ApplyCemuVolChecks(savedata.cemuvol);
	m_cemuGimic.SetCheck(savedata.cemuGimic ? BST_CHECKED : BST_UNCHECKED);
	if (in.dwMajorVersion <= 5) {
		m_evr.EnableWindow(FALSE);
		m_con.EnableWindow(FALSE);
		m_a.EnableWindow(FALSE);
	}
	m_mp3orig.SetCheck(savedata.mp3orig);
	m_audiost.SetCheck(savedata.audiost);
	m_24.SetCheck(savedata.bit24);
	m_32bit.SetCheck(savedata.bit32);
	m_m4a.SetCheck(savedata.m4a);
	m_upscale.SetCheck(savedata.upscale_enable ? BST_CHECKED : BST_UNCHECKED);
	SetDlgItemText(IDC_STATIC_R_SURROUND, LL14(L"サラウンド", L"Surround", L"Surround", L"Surround", L"Surround", L"서라운드", L"环绕声", L"محيطي", L"Объём", L"Surround", L"Surround", L"Surround", L"Surround", L"Surround"));
	m_surround.SetMode(2);
	m_surround.SetRange(0, 100);
	{
		int sv = savedata.surround;
		if (sv < 0) sv = 0;
		if (sv > 100) sv = 100;
		savedata.surround = sv;
		m_surround.SetPos(sv);
		CString ss; ss.Format(L"%d", sv);
		m_surroundVal.SetWindowText(ss);
	}
	if (m_midPreferKpi.GetSafeHwnd())
		m_midPreferKpi.SetCheck(savedata.midPlayPrefer == 0 ? BST_CHECKED : BST_UNCHECKED);
	if (m_midPreferVst.GetSafeHwnd())
		m_midPreferVst.SetCheck(savedata.midPlayPrefer == 1 ? BST_CHECKED : BST_UNCHECKED);
	if (m_midPreferHost.GetSafeHwnd())
		m_midPreferHost.SetCheck(savedata.midPlayPrefer == 2 ? BST_CHECKED : BST_UNCHECKED);
	SetDlgItemText(IDC_STATIC_MID_PREFER, LL14(L"MIDI再生", L"MIDI play", L"Lecture MIDI", L"Riproduzione MIDI", L"Reproducción MIDI", L"MIDI 재생", L"MIDI播放", L"تشغيل MIDI", L"Воспроизведение MIDI", L"MIDI-Wiedergabe", L"Reprodução MIDI", L"MIDI-weergave", L"Odtwarzanie MIDI", L"MIDI oynatma"));
	SetDlgItemText(IDC_STATIC_VST_HOST, LL14(L"プリセット", L"Preset", L"Préréglage", L"Preset", L"Preajuste", L"프리셋", L"预设", L"إعداد مسبق", L"Пресет", L"Preset", L"Predefinição", L"Preset", L"Ustawienie", L"Ön ayar"));
	SetDlgItemText(IDC_MID_PREFER_KPI, LL14(L"KPI優先", L"Prefer KPI", L"Preferer KPI", L"Preferisci KPI", L"Preferir KPI", L"KPI 우선", L"优先KPI", L"تفضيل KPI", L"Предпочитать KPI", L"KPI bevorzugen", L"Preferir KPI", L"KPI verkiezen", L"Preferuj KPI", L"KPI tercih"));
	SetDlgItemText(IDC_MID_PREFER_VST, LL14(L"VST優先", L"Prefer VST", L"Preferer VST", L"Preferisci VST", L"Preferir VST", L"VST 우선", L"优先VST", L"تفضيل VST", L"Предпочитать VST", L"VST bevorzugen", L"Preferir VST", L"VST verkiezen", L"Preferuj VST", L"VST tercih"));
	SetDlgItemText(IDC_MID_PREFER_HOST, LL14(L"ホスト", L"Host", L"Hote", L"Host", L"Host", L"호스트", L"主机", L"مضيف", L"Хост", L"Host", L"Host", L"Host", L"Host", L"Host"));
	SetDlgItemText(IDC_STATIC_VST_MULTI, LL14(L"MIDI出力", L"MIDI out", L"Sortie MIDI", L"Uscita MIDI", L"Salida MIDI", L"MIDI 출력", L"MIDI输出", L"خرج MIDI", L"MIDI-выход", L"MIDI-Out", L"Saída MIDI", L"MIDI-uit", L"Wyjscie MIDI", L"MIDI cikis"));
	SetDlgItemText(IDC_STATIC_VST_DLL, LL14(L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST", L"GS VST"));
	SetDlgItemText(IDC_STATIC_VST_EXTRA, LL14(L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST", L"XG VST"));
	SetDlgItemText(IDC_STATIC_VST_GS_SF2, LL14(L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2", L"GS SF2"));
	SetDlgItemText(IDC_STATIC_VST_XG_SF2, LL14(L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2", L"XG SF2"));
	SetDlgItemText(IDC_VST_SCAN_NOW, LL14(L"再", L"Scan", L"Scan", L"Scan", L"Scan", L"재", L"再", L"مسح", L"Скан", L"Scan", L"Scan", L"Scan", L"Skan", L"Tara"));
	if (m_vstGsSf2.GetSafeHwnd())
		m_vstGsSf2.SetWindowText(savedata.vstGsSoundFont);
	if (m_vstXgSf2.GetSafeHwnd())
		m_vstXgSf2.SetWindowText(savedata.vstXgSoundFont);
	m_vstExtraPath.SetWindowText(savedata.vstExtraPath);
	m_vstMultiDll.SetWindowText(savedata.vstMultiDll);
	SuggestCompanionSf2(m_vstMultiDll, m_vstGsSf2);
	SuggestCompanionSf2(m_vstExtraPath, m_vstXgSf2);
	EnableGsXgSf2Fields();
	FillVstMultiCombo();
	FillVstHostPresetCombo();
	ApplyMidPreferUi();
	LayoutMidiVstRows();
	m_speaker.ResetContent();
	m_speaker.AddString(LL14(L"ステレオ (2ch)", L"Stereo (2ch)", L"Stéréo (2ch)", L"Stereo (2ch)", L"Estéreo (2ch)", L"스테레오 (2ch)", L"立体声 (2ch)", L"ستيريو (2ch)", L"Стерео (2ch)", L"Stereo (2ch)", L"Estéreo (2ch)", L"Stereo (2ch)", L"Stereo (2ch)", L"Stereo (2ch)"));
	m_speaker.AddString(LL14(L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2,1ch (G+D+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (左+右+低音)", L"2.1ش (يسار+يمين+باس)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)", L"2.1ch (L+R+LFE)"));
	m_speaker.AddString(LL14(L"4ch (クアッド)", L"4ch (quad)", L"4 canaux (quad)", L"4ch (quad)", L"4 canales (cuad.)", L"4채널 (쿼드)", L"四声道（环绕）", L"4 قنوات", L"4 канала (квад)", L"4 Kanäle (Quad)", L"4 canais (quad)", L"4 kanalen (quad)", L"4 kanały (quad)", L"4 kanal (quad)"));
	m_speaker.AddString(LL14(L"5.1ch サラウンド", L"5.1 surround", L"Surround 5.1", L"Surround 5.1", L"Sonido envolvente 5.1", L"5.1 서라운드", L"5.1 环绕声", L"صوت محيطي 5.1", L"Объёмный 5.1", L"5.1 Surround", L"Surround 5.1", L"5.1 surround", L"Dźwięk przestrzenny 5.1", L"5.1 surround"));
	m_speaker.AddString(LL14(L"7.1ch サラウンド", L"7.1 surround", L"Surround 7.1", L"Surround 7.1", L"Sonido envolvente 7.1", L"7.1 서라운드", L"7.1 环绕声", L"صوت محيطي 7.1", L"Объёмный 7.1", L"7.1 Surround", L"Surround 7.1", L"7.1 surround", L"Dźwięk przestrzenny 7.1", L"7.1 surround"));
	m_speaker.AddString(LL14(L"オリジナル（マッピングなし）", L"Original (no channel mapping)", L"Original (sans mappage)", L"Originale (nessun mapping)", L"Original (sin mapeo)", L"원본(채널 매핑 없음)", L"原始（不映射声道）", L"أصلي (بدون تعيين قنوات)", L"Исходный канал без микширования", L"Original (kein Kanal-Mapping)", L"Original (sem mapeamento)", L"Origineel (geen kanaal-mapping)", L"Oryginał (bez mapowania kanałów)", L"Orijinal (kanal eşlemesi yok)"));
	{
		int sp = savedata.speaker_layout;
		if (sp < 0 || sp > 5) sp = 0;
		m_speaker.SetCurSel(sp);
	}


	CCustomControlUtility::BeginDialogToolTip(m_tooltip, this);
	if (m_help.GetSafeHwnd())
		m_tooltip.AddTool(&m_help, LL14(L"操作ガイドを表示", L"Show operation guide", L"Afficher le guide", L"Mostra guida", L"Mostrar guía", L"조작 가이드 표시", L"显示操作指南", L"إظهار الدليل", L"Показать руководство", L"Bedienungsanleitung", L"Mostrar guia", L"Handleiding tonen", L"Pokaż przewodnik", L"İşlem kılavuzunu göster"));
	if (m_vstHostPreset.GetSafeHwnd())
		m_tooltip.AddTool(&m_vstHostPreset, LL14(
		L"VSTホストで保存したプリセット。VSTホスト優先のときこの音色配線でMIDIを鳴らします。",
		L"Preset saved in VST Host. Used for MIDI when Prefer Host is selected.",
		L"Preréglage de l'hote VST. Utilise en MIDI si Hote est choisi.",
		L"Preset dell'host VST. Usato in MIDI se Host e selezionato.",
		L"Preset del host VST. Se usa en MIDI si se elige Host.",
		L"VST 호스트에 저장한 프리셋. 호스트 우선일 때 이 배선으로 MIDI를 재생합니다.",
		L"VST主机中保存的预设。选择主机优先时用此音色连线播放MIDI。",
		L"إعداد مضيف VST. يُستخدم لـ MIDI عند اختيار المضيف.",
		L"Пресет VST-хоста. Играет MIDI при выборе «Хост».",
		L"Im VST-Host gespeichertes Preset. Für MIDI bei Host-Vorrang.",
		L"Preset do host VST. Usado no MIDI se Host estiver selecionado.",
		L"Preset van de VST-host. Voor MIDI als Host is gekozen.",
		L"Preset hosta VST. Do MIDI gdy wybrano Host.",
		L"VST host on ayari. Host tercihinde MIDI bu baglantiyla calar."));
	m_tooltip.AddTool(&m_vstMultiCombo, LL14(
		L"接続中のMIDI出力機器。GS/XG の明示VSTが両方空のときに使います。先頭はWindows MIDIマッパー。",
		L"Connected MIDI outputs. Used when both GS and XG VSTs are empty. First item is Windows MIDI Mapper.",
		L"Sorties MIDI connectees. Utilisees si GS et XG sont vides. Premier = MIDI Mapper.",
		L"Uscite MIDI collegate. Usate se GS e XG sono vuoti. Primo = MIDI Mapper.",
		L"Salidas MIDI conectadas. Se usan si GS y XG estan vacios. Primero = MIDI Mapper.",
		L"연결된 MIDI 출력. GS/XG VST가 둘 다 비었을 때 사용. 첫 항목은 MIDI Mapper.",
		L"已连接的MIDI输出。GS/XG 显式VST都空时使用。第一项为 Windows MIDI Mapper。",
		L"مخارج MIDI المتصلة. تُستخدم عند فراغ GS وXG. الأول = MIDI Mapper.",
		L"Подключённые MIDI-выходы. Если GS и XG пусты. Первый = MIDI Mapper.",
		L"Angeschlossene MIDI-Ausgaenge. Wenn GS und XG leer. Erstes = MIDI Mapper.",
		L"Saídas MIDI ligadas. Usadas se GS e XG estiverem vazios. Primeiro = MIDI Mapper.",
		L"Aangesloten MIDI-uitgangen. Als GS en XG leeg zijn. Eerste = MIDI Mapper.",
		L"Podlaczone wyjscia MIDI. Gdy GS i XG puste. Pierwsze = MIDI Mapper.",
		L"Bagli MIDI cikislar. GS ve XG bossa kullanilir. Ilk = MIDI Mapper."));
	m_tooltip.AddTool(&m_vstScanNow, LL14(
		L"接続中のMIDI出力機器を再検出します",
		L"Rescan connected MIDI output devices",
		L"Rechercher les sorties MIDI connectees",
		L"Rileva di nuovo le uscite MIDI",
		L"Volver a detectar salidas MIDI",
		L"연결된 MIDI 출력을 다시 찾습니다",
		L"重新检测已连接的MIDI输出",
		L"إعادة كشف مخارج MIDI",
		L"Повторить поиск MIDI-выходов",
		L"MIDI-Ausgaenge erneut erkennen",
		L"Detetar de novo saídas MIDI",
		L"MIDI-uitgangen opnieuw zoeken",
		L"Ponownie wykryj wyjscia MIDI",
		L"Bagli MIDI cikislarini yeniden tara"));
	m_tooltip.AddTool(&m_vstMultiDll, LL14(
		L"GS用 VST/SoundFont（SC-VA・SGM-V2.01.sf2 等）。XGリセットが無いSMFで使います。空ならXG側、両方空ならMIDIマッパー。",
		L"GS VSTi / SoundFont (SC-VA, SGM-V2.01.sf2, etc.). Used when the SMF has no XG reset. Empty falls back to XG; both empty uses MIDI Mapper.",
		L"VSTi/SoundFont GS (SC-VA, SGM-V2.01.sf2). Utilise si le SMF n'a pas de reset XG. Vide = XG; les deux vides = MIDI Mapper.",
		L"VSTi/SoundFont GS (SC-VA, SGM-V2.01.sf2). Usato se lo SMF non ha reset XG. Vuoto = XG; entrambi vuoti = MIDI Mapper.",
		L"VSTi/SoundFont GS (SC-VA, SGM-V2.01.sf2). Se usa si el SMF no tiene reset XG. Vacio = XG; ambos vacios = MIDI Mapper.",
		L"GS용 VSTi/SoundFont(SC-VA, SGM-V2.01.sf2 등). XG 리셋이 없는 SMF에서 사용. 비면 XG, 둘 다 비면 MIDI Mapper.",
		L"GS用 VSTi/SoundFont（SC-VA、SGM-V2.01.sf2 等）。SMF 无 XG 复位时使用。空则用 XG，都空则 MIDI Mapper。",
		L"VSTi/SoundFont لـ GS. يُستخدم إن لم يكن في SMF إعادة XG. فارغ=XG؛ كلاهما فارغ=MIDI Mapper.",
		L"VSTi/SoundFont GS (SC-VA, SGM-V2.01.sf2). Если в SMF нет XG reset. Пусто = XG; оба пусты = MIDI Mapper.",
		L"GS-VSTi/SoundFont (SC-VA, SGM-V2.01.sf2). Bei SMF ohne XG-Reset. Leer = XG; beide leer = MIDI Mapper.",
		L"VSTi/SoundFont GS (SC-VA, SGM-V2.01.sf2). Usado se o SMF não tiver reset XG. Vazio = XG; ambos vazios = MIDI Mapper.",
		L"GS-VSTi/SoundFont (SC-VA, SGM-V2.01.sf2). Bij SMF zonder XG-reset. Leeg = XG; beide leeg = MIDI Mapper.",
		L"VSTi/SoundFont GS (SC-VA, SGM-V2.01.sf2). Gdy SMF nie ma resetu XG. Puste = XG; oba puste = MIDI Mapper.",
		L"GS VSTi/SoundFont (SC-VA, SGM-V2.01.sf2). SMF'de XG reset yoksa. Bos = XG; ikisi de bos = MIDI Mapper."));
	m_tooltip.AddTool(&m_vstExtraPath, LL14(
		L"XG用 VST/SoundFont（S-YXG50・SGM-V2.01.sf2 等）。XG System On があるSMFで使います。空ならGS側。",
		L"XG VSTi / SoundFont (S-YXG50, SGM-V2.01.sf2, etc.). Used when the SMF has XG System On. Empty falls back to GS.",
		L"VSTi/SoundFont XG (S-YXG50, SGM-V2.01.sf2). Utilise si le SMF a XG System On. Vide = GS.",
		L"VSTi/SoundFont XG (S-YXG50, SGM-V2.01.sf2). Usato se lo SMF ha XG System On. Vuoto = GS.",
		L"VSTi/SoundFont XG (S-YXG50, SGM-V2.01.sf2). Se usa si el SMF tiene XG System On. Vacio = GS.",
		L"XG용 VSTi/SoundFont(S-YXG50, SGM-V2.01.sf2 등). XG System On이 있는 SMF에서 사용. 비면 GS.",
		L"XG用 VSTi/SoundFont（S-YXG50、SGM-V2.01.sf2 等）。SMF 含 XG System On 时使用。空则用 GS。",
		L"VSTi/SoundFont لـ XG. يُستخدم عند وجود XG System On. فارغ=GS.",
		L"VSTi/SoundFont XG (S-YXG50, SGM-V2.01.sf2). Если в SMF есть XG System On. Пусто = GS.",
		L"XG-VSTi/SoundFont (S-YXG50, SGM-V2.01.sf2). Bei SMF mit XG System On. Leer = GS.",
		L"VSTi/SoundFont XG (S-YXG50, SGM-V2.01.sf2). Usado se o SMF tiver XG System On. Vazio = GS.",
		L"XG-VSTi/SoundFont (S-YXG50, SGM-V2.01.sf2). Bij SMF met XG System On. Leeg = GS.",
		L"VSTi/SoundFont XG (S-YXG50, SGM-V2.01.sf2). Gdy SMF ma XG System On. Puste = GS.",
		L"XG VSTi/SoundFont (S-YXG50, SGM-V2.01.sf2). SMF'de XG System On varsa. Bos = GS."));
	if (m_vstGsSf2.GetSafeHwnd())
		m_tooltip.AddTool(&m_vstGsSf2, LL14(
		L"GS側 juicySF 等へ読み込む SoundFont。空ならプラグインと同じフォルダの SGM*.sf2 を自動。GS欄が .sf2 直指定なら不要（読み取り専用）。",
		L"SoundFont for the GS juicySF-style plugin. Empty auto-picks SGM*.sf2 beside the plugin. Read-only if the GS slot is already a .sf2.",
		L"SoundFont pour le plugin GS (juicySF). Vide = SGM*.sf2 à côté du plugin. Lecture seule si GS est deja un .sf2.",
		L"SoundFont per il plugin GS (juicySF). Vuoto = SGM*.sf2 accanto al plugin. Sola lettura se GS e gia .sf2.",
		L"SoundFont del plugin GS (juicySF). Vacio = SGM*.sf2 junto al plugin. Solo lectura si GS ya es .sf2.",
		L"GS juicySF 등에 넣을 SoundFont. 비면 플러그인 폴더의 SGM*.sf2. GS가 .sf2면 읽기 전용.",
		L"注入 GS 侧 juicySF 等的 SoundFont。空则自动用插件同目录 SGM*.sf2。GS 已是 .sf2 时只读。",
		L"SoundFont لإضافة GS مثل juicySF. فارغ=SGM بجانب الإضافة. للقراءة فقط إن كان GS ملف .sf2.",
		L"SoundFont для GS (juicySF). Пусто = SGM*.sf2 рядом с плагином. Только чтение, если GS уже .sf2.",
		L"SoundFont für GS-juicySF. Leer = SGM*.sf2 neben dem Plugin. Schreibgeschuetzt, wenn GS schon .sf2 ist.",
		L"SoundFont para o plugin GS (juicySF). Vazio = SGM*.sf2 ao lado do plugin. So leitura se GS ja for .sf2.",
		L"SoundFont voor GS-juicySF. Leeg = SGM*.sf2 naast de plugin. Alleen-lezen als GS al .sf2 is.",
		L"SoundFont dla GS (juicySF). Puste = SGM*.sf2 obok wtyczki. Tylko odczyt, gdy GS to juz .sf2.",
		L"GS juicySF SoundFont. Bos = eklenti klasorundeki SGM*.sf2. GS zaten .sf2 ise salt okunur."));
	if (m_vstXgSf2.GetSafeHwnd())
		m_tooltip.AddTool(&m_vstXgSf2, LL14(
		L"XG側 juicySF 等へ読み込む SoundFont。空ならプラグインと同じフォルダの SGM*.sf2 を自動。XG欄が .sf2 直指定なら不要（読み取り専用）。",
		L"SoundFont for the XG juicySF-style plugin. Empty auto-picks SGM*.sf2 beside the plugin. Read-only if the XG slot is already a .sf2.",
		L"SoundFont pour le plugin XG (juicySF). Vide = SGM*.sf2 à côté du plugin. Lecture seule si XG est deja un .sf2.",
		L"SoundFont per il plugin XG (juicySF). Vuoto = SGM*.sf2 accanto al plugin. Sola lettura se XG e gia .sf2.",
		L"SoundFont del plugin XG (juicySF). Vacio = SGM*.sf2 junto al plugin. Solo lectura si XG ya es .sf2.",
		L"XG juicySF 등에 넣을 SoundFont. 비면 플러그인 폴더의 SGM*.sf2. XG가 .sf2면 읽기 전용.",
		L"注入 XG 侧 juicySF 等的 SoundFont。空则自动用插件同目录 SGM*.sf2。XG 已是 .sf2 时只读。",
		L"SoundFont لإضافة XG مثل juicySF. فارغ=SGM بجانب الإضافة. للقراءة فقط إن كان XG ملف .sf2.",
		L"SoundFont для XG (juicySF). Пусто = SGM*.sf2 рядом с плагином. Только чтение, если XG уже .sf2.",
		L"SoundFont für XG-juicySF. Leer = SGM*.sf2 neben dem Plugin. Schreibgeschuetzt, wenn XG schon .sf2 ist.",
		L"SoundFont para o plugin XG (juicySF). Vazio = SGM*.sf2 ao lado do plugin. So leitura se XG ja for .sf2.",
		L"SoundFont voor XG-juicySF. Leeg = SGM*.sf2 naast de plugin. Alleen-lezen als XG al .sf2 is.",
		L"SoundFont dla XG (juicySF). Puste = SGM*.sf2 obok wtyczki. Tylko odczyt, gdy XG to juz .sf2.",
		L"XG juicySF SoundFont. Bos = eklenti klasorundeki SGM*.sf2. XG zaten .sf2 ise salt okunur."));
	m_tooltip.AddTool(GetDlgItem(IDOK), LL14(L"設定を保存して閉じます", L"Save settings and close", L"Enregistrer les paramètres et fermer", L"Salva impostazioni e chiudi", L"Guardar ajustes y cerrar", L"설정 저장 후 닫기", L"保存设置并关闭", L"حفظ الإعدادات وإغلاق", L"Сохранить настройки и закрыть", L"Einstellungen speichern und schließen", L"Salvar configurações e fechar", L"Instellingen opslaan en sluiten", L"Zapisz ustawienia i zamknij", L"Ayarları kaydet ve kapat"));	m_tooltip.AddTool(GetDlgItem(IDCANCEL), LL14(L"保存せずに閉じます", L"Close without saving", L"Fermer sans enregistrer", L"Chiudi senza salvare", L"Cerrar sin guardar", L"저장하지 않고 닫기", L"不保存并关闭", L"إغلاق دون حفظ", L"Закрыть без сохранения", L"Ohne Speichern schließen", L"Fechar sem salvar", L"Sluiten zonder opslaan", L"Zamknij bez zapisywania", L"Kaydetmeden kapat"));
	m_tooltip.AddTool(GetDlgItem(IDC_COMBO2), LL14(L"DirectSoundの出力デバイスを選択します", L"Select DirectSound output device", L"Choisir le périphérique de sortie DirectSound", L"Seleziona dispositivo di uscita DirectSound", L"Seleccionar dispositivo de salida DirectSound", L"DirectSound 출력 장치 선택", L"选择 DirectSound 输出设备", L"اختر جهاز إخراج DirectSound", L"Выбрать устройство вывода DirectSound", L"DirectSound-Ausgabegerät wählen", L"Selecionar dispositivo de saída DirectSound", L"DirectSound-uitvoerapparaat kiezen", L"Wybierz urządzenie wyjściowe DirectSound", L"DirectSound çıkış aygıtını seç"));
	m_tooltip.AddTool(GetDlgItem(IDC_COMBO_MICDEV), LL14(L"WAV保存時のマイクミックス／録音に使うマイク端末を選びます", L"Select microphone for WAV mic-mix / recording", L"Choisir le micro pour le mix WAV / enregistrement", L"Scegli il microfono per mix WAV / registrazione", L"Elegir microfono para mix WAV / grabacion", L"WAV 마이크 믹스/녹음에 쓸 마이크 선택", L"选择用于WAV麦克风混音/录音的麦克风", L"اختر الميكروفون لمزج/تسجيل WAV", L"Выберите микрофон для микса/записи WAV", L"Mikrofon für WAV-Mix / Aufnahme wählen", L"Escolher microfone para mix WAV / gravacao", L"Kies microfoon voor WAV-mix / opname", L"Wybierz mikrofon do miksu/nagrania WAV", L"WAV miks/kayıt için mikrofon seçin"));
	m_tooltip.AddTool(GetDlgItem(IDC_FONT), LL14(L"メイン画面のフォントを設定します", L"Set main window font", L"Definir la police de la fenêtre principale", L"Imposta carattere finestra principale", L"Establecer fuente de ventana principal", L"메인 화면 글꼴 설정", L"设置主窗口字体", L"تعيين خط النافذة الرئيسية", L"Задать шрифт главного окна", L"Schriftart des Hauptfensters festlegen", L"Definir fonte da janela principal", L"Lettertype hoofdvenster instellen", L"Ustaw czcionke okna glownego", L"Ana pencere yazi tipini ayarla"));
	m_tooltip.AddTool(GetDlgItem(IDC_FONT2), LL14(L"リスト画面（プレイリスト等）のフォントを設定します", L"Set list view font (playlist, etc.)", L"Definir la police des vues liste (playlist, etc.)", L"Imposta carattere viste elenco (playlist, ecc.)", L"Establecer fuente de listas (playlist, etc.)", L"목록 화면(재생 목록 등) 글꼴 설정", L"设置列表界面（播放列表等）字体", L"تعيين خط عرض القائمة (قائمة التشغيل، إلخ)", L"Задать шрифт списков (плейлист и т.д.)", L"Schriftart für Listenansichten festlegen", L"Definir fonte das listas (playlist etc.)", L"Lettertype lijstweergaven instellen", L"Ustaw czcionke widokow listy", L"Liste gorunumu yazi tipini ayarla"));
	m_tooltip.AddTool(GetDlgItem(IDCANCEL2), LL14(L"再生中の使用DirectShowフィルタを表示します。", L"Show DirectShow filters in use during playback.", L"Afficher les filtres DirectShow utilises pendant la lecture.", L"Mostra filtri DirectShow in uso durante la riproduzione.", L"Mostrar filtros DirectShow en uso durante la reproducción.", L"재생 중 사용 중인 DirectShow 필터 표시.", L"显示播放中使用的 DirectShow 过滤器。", L"إظهار مرشحات DirectShow المستخدمة أثناء التشغيل.", L"Показать фильтры DirectShow при воспроизведении.", L"DirectShow-Filter wahrend der Wiedergabe anzeigen.", L"Mostrar filtros DirectShow em uso durante reprodução.", L"DirectShow-filters tonen tijdens afspelen.", L"Pokaż filtry DirectShow uzywane podczas odtwarzania.", L"Çalma sirasinda kullanılan DirectShow filtrelerini göster."));
	m_tooltip.AddTool(GetDlgItem(IDCANCEL3), LL14(L"プラグイン一覧を表示します。", L"Show plugin list.", L"Afficher la liste des plugins.", L"Mostra elenco plugin.", L"Mostrar lista de plugins.", L"플러그인 목록 표시.", L"显示插件列表。", L"إظهار قائمة الإضافات.", L"Показать список плагинов.", L"Plugin-Liste anzeigen.", L"Mostrar lista de plugins.", L"Pluginlijst tonen.", L"Pokaż liste wtyczek.", L"Eklenti listesini göster."));
	m_tooltip.AddTool(&m_kpiPluginDl, LL14(
		L"公式 Plugins.zip をダウンロードし、このプログラムと同じフォルダへ展開します。",
		L"Download official Plugins.zip and extract next to this program.",
		L"Télécharger Plugins.zip officiel et extraire à côté du programme.",
		L"Scarica Plugins.zip ufficiale e estrai accanto al programma.",
		L"Descargar Plugins.zip oficial y extraer junto al programa.",
		L"공식 Plugins.zip을 받아 이 프로그램과 같은 폴더에 펼칩니다.",
		L"下载官方 Plugins.zip 并解压到本程序同目录。",
		L"تنزيل Plugins.zip الرسمي واستخراجه بجانب البرنامج.",
		L"Скачать официальный Plugins.zip и распаковать рядом с программой.",
		L"Offizielles Plugins.zip laden und neben das Programm entpacken.",
		L"Descarregar Plugins.zip oficial e extrair ao lado do programa.",
		L"Officiele Plugins.zip downloaden en naast het programma uitpakken.",
		L"Pobierz oficjalny Plugins.zip i rozpakuj obok programu.",
		L"Resmi Plugins.zip indirip programla aynı klasore ac."));
	m_tooltip.AddTool(&m_kpiPluginReload, LL14(
		L"exe フォルダ配下の .kpi を最初から読み直します。",
		L"Re-scan .kpi files under the exe folder from scratch.",
		L"Relire les .kpi sous le dossier exe.",
		L"Rileggi i .kpi sotto la cartella exe.",
		L"Volver a leer los .kpi bajo la carpeta exe.",
		L"exe 폴더 아래 .kpi를 처음부터 다시 읽습니다.",
		L"从头重新扫描 exe 目录下的 .kpi。",
		L"إعادة قراءة ملفات .kpi تحت مجلد البرنامج.",
		L"Перечитать .kpi в папке exe с начала.",
		L".kpi unter dem Exe-Ordner neu einlesen.",
		L"Relê os .kpi sob a pasta do exe.",
		L".kpi onder de exe-map opnieuw inlezen.",
		L"Wczytaj ponownie pliki .kpi w folderze exe.",
		L"exe klasorundeki .kpi dosyalarıni bastan oku."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK1), LL14(L"Windows Vista/7以降で有効です。\nIndeoを用いた動画の場合OFFにしてください。\nそれ以外はONでいいです。", L"Effective on Windows Vista/7+.\nTurn OFF for Indeo video.\nOtherwise ON.", L"Actif sous Windows Vista/7+.\nDesactiver pour video Indeo.\nSinon laissez active.", L"Attivo su Windows Vista/7+.\nDisattiva per video Indeo.\nAltrimenti lascia attivo.", L"Efectivo en Windows Vista/7+.\nDesactivar para video Indeo.\nEn otros casos dejar activado.", L"Windows Vista/7 이상에서 유효.\nIndeo 동영상은 끄세요.\n그 외는 켜두면 됩니다.", L"Windows Vista/7 及以上有效。\nIndeo 视频请关闭。\n其他情况可开启。", L"فعّال على Windows Vista/7+.\nأوقفه لفيديو Indeo.\nوإلا اتركه مفعّلاً.", L"Действует в Windows Vista/7+.\nВыключите для видео Indeo.\nИначе оставьте включенным.", L"Unter Windows Vista/7+ wirksam.\nBei Indeo-Video AUS.\nSonst AN lassen.", L"Efetivo no Windows Vista/7+.\nDesative para video Indeo.\nCaso contrario deixe ativo.", L"Actief op Windows Vista/7+.\nUit voor Indeo-video.\nAnders aan laten.", L"Dziala w Windows Vista/7+.\nWylacz dla wideo Indeo.\nW pozostalych przypadkach włącz.", L"Windows Vista/7+ uzerinde gecerli.\nIndeo videosu için kapat.\nDiger durumlarda acik birak."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK2), LL14(L"Windows Vista/7以降で有効です。\nデスクトップコンポジション(Aero)を使用するかどうかを選択します。\n使用しないにするとEVRじゃなくても動画画面はきれいになります。", L"Effective on Vista/7+.\nUse desktop composition (Aero).\nWithout it, video may still look good without EVR.", L"Actif sous Vista/7+.\nUtiliser la composition bureau (Aero).\nSans Aero, la video peut rester nette sans EVR.", L"Attivo su Vista/7+.\nUsa composizione desktop (Aero).\nSenza Aero, il video puo essere comunque nitido.", L"Efectivo en Vista/7+.\nUsar composicion de escritorio (Aero).\nSin Aero, el video puede verse bien sin EVR.", L"Vista/7+에서 유효.\n데스크톱 컴포지션(Aero) 사용 여부.\n끄면 EVR 없이도 화질이 좋을 수 있음.", L"Vista/7+ 有效。\n是否使用桌面合成(Aero)。\n关闭时无 EVR 也可能画面清晰。", L"فعّال على Vista/7+.\nاستخدام تركيب سطح المكتب (Aero).\nبدونه قد يبدو الفيديو جيداً.", L"Действует в Vista/7+.\nКомпозиция рабочего стола (Aero).\nБез нее видео может быть четким без EVR.", L"Unter Vista/7+.\nDesktop-Komposition (Aero).\nOhne Aero kann Video auch ohne EVR gut aussehen.", L"Efetivo no Vista/7+.\nComposição da área de trabalho (Aero).\nSem Aero, video pode ficar bom sem EVR.", L"Actief op Vista/7+.\nBureauscompositie (Aero).\nZonder Aero kan video toch scherp zijn.", L"Dziala w Vista/7+.\nKompozycja pulpitu (Aero).\nBez Aero obraz moze byc dobry bez EVR.", L"Vista/7+ uzerinde gecerli.\nMasaustu bilesimi (Aero).\nKapalı olsa bile EVR olmadan video iyi olabilir."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK3), LL14(L"Windows 10以降で有効です。\nアクリルモード（半透明ぼかし背景）を使用するかどうか決めます。", L"Effective on Windows 10+.\nEnable acrylic mode (translucent blurred background).", L"Actif sous Windows 10+.\nActiver le mode acrylique (fond flou translucide).", L"Attivo su Windows 10+.\nAbilita modalità acrilica (sfondo sfocato traslucido).", L"Efectivo en Windows 10+.\nActivar modo acrilico (fondo borroso translucido).", L"Windows 10+에서 유효.\n아크릴 모드(반투명 흐림 배경) 사용 여부.", L"Windows 10+ 有效。\n是否启用亚克力模式（半透明模糊背景）。", L"فعّال على Windows 10+.\nتفعيل وضع الأكريليك (خلفية ضبابية شفافة).", L"Действует в Windows 10+.\nРежим акрила (полупрозрачный размытый фон).", L"Unter Windows 10+.\nAcryl-Modus (transparenter Unscharfe-Hintergrund).", L"Efetivo no Windows 10+.\nModo acrilico (fundo desfocado translucido).", L"Actief op Windows 10+.\nAcrylmodus (doorzichtige wazige achtergrond).", L"Dziala w Windows 10+.\nTryb akrylowy (polprzezroczyste rozmyte tlo).", L"Windows 10+ uzerinde gecerli.\nAkrilik mod (yarim saydam bulanik arka plan)."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK27), LL14(L"動画にffdshowを使うかどうか選択します。\nWindows7の場合、デフォルトでDivxなどを再生できるのでそちらを使いたい人はOFFにしてください。", L"Use ffdshow for video.\nOn Win7, DivX works by default; turn OFF if you prefer that.", L"Utiliser ffdshow pour la video.\nSous Win7, DivX fonctionne par défaut ; desactivez si vous preferez.", L"Usa ffdshow per i video.\nSu Win7 DivX funziona di default; disattiva se preferisci quello.", L"Usar ffdshow para video.\nEn Win7 DivX funciona por defecto; desactiva si lo prefieres.", L"동영상에 ffdshow 사용 여부.\nWin7에서는 DivX가 기본이므로 그쪽을 쓰려면 끄세요.", L"选择视频是否使用 ffdshow。\nWin7 默认可用 DivX 等，想用后者请关闭。", L"استخدام ffdshow للفيديو.\nفي Win7 يعمل DivX افتراضياً؛ أوقفه إن فضّلت ذلك.", L"Использовать ffdshow для видео.\nВ Win7 DivX по умолчанию; выключите, если предпочитаете его.", L"ffdshow für Video.\nUnter Win7 funktioniert DivX standardmassig; AUS wenn gewunscht.", L"Usar ffdshow para video.\nNo Win7 DivX funciona por padrao; desligue se preferir.", L"ffdshow voor video.\nOp Win7 werkt DivX standaard; uit als je dat wilt.", L"Uzyj ffdshow do wideo.\nW Win7 DivX dziala domyslnie; wylacz jesli wolisz.", L"Video için ffdshow kullan.\nWin7'de DivX varsayilan; onu tercih ediyorsan kapat."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK30), LL14(L"vobとdatファイルはHaaliを通さないように作られていますが、\nvobに複数音声があるときにはチェックを入れて下さい。", L"vob/dat skip Haali by default.\nCheck when vob has multiple audio tracks.", L"vob/dat ignore Haali par défaut.\nCochez si le vob a plusieurs pistes audio.", L"vob/dat saltano Haali di default.\nSpunta se il vob ha piu tracce audio.", L"vob/dat omiten Haali por defecto.\nMarca si el vob tiene varias pistas de audio.", L"vob/dat는 기본적으로 Haali를 거치지 않습니다.\nvob에 다중 음성이 있으면 체크하세요.", L"vob/dat 默认不经过 Haali。\nvob 有多条音轨时请勾选。", L"vob/dat يتخطى Haali افتراضياً.\nحدّد عند وجود عدة مسارات صوتية في vob.", L"vob/dat по умолчанию без Haali.\nОтметьте, если в vob несколько аудiodорожек.", L"vob/dat uberspringt Haali standardmassig.\nAnhaken bei mehreren Audiospuren in vob.", L"vob/dat ignora Haali por padrao.\nMarque se o vob tiver varias faixas de audio.", L"vob/dat slaat Haali standaard over.\nVink aan bij meerdere audiosporen in vob.", L"vob/dat domyslnie omija Haali.\nZaznacz, gdy vob ma wiele sciezek audio.", L"vob/dat varsayilan olarak Haali kullanmaz.\nvob'da birden fazla ses varsa isaretle."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK31), LL14(L"動画にHaaliを使いません。\n動画が重いと思った時や複数音声が無い時はチェックを入れると軽くなります。", L"Do not use Haali for video.\nCheck if video is heavy or has no multiple audio.", L"Ne pas utiliser Haali pour la video.\nCochez si la video est lourde ou sans pistes multiples.", L"Non usare Haali per i video.\nSpunta se il video e pesante o senza audio multiplo.", L"No usar Haali para video.\nMarca si el video es pesado o no tiene audio multiple.", L"동영상에 Haali를 사용하지 않습니다.\n무겁거나 다중 음성이 없으면 체크하면 가벼워집니다.", L"视频不使用 Haali。\n感觉卡顿时或无多音轨时可勾选以减轻负担。", L"عدم استخدام Haali للفيديو.\nحدّد إذا كان الفيديو ثقيلاً أو بلا مسارات متعددة.", L"Не использовать Haali для видео.\nОтметьте, если видео тяжелое или без нескольких дорожек.", L"Haali für Video nicht verwenden.\nAnhaken bei schwerem Video oder ohne Mehrspur-Audio.", L"Não usar Haali para video.\nMarque se o video for pesado ou sem audio multiplo.", L"Geen Haali voor video.\nVink aan bij zware video of zonder meerdere audiosporen.", L"Nie uzywaj Haali do wideo.\nZaznacz, gdy wideo jest ciezkie lub bez wielu sciezek.", L"Video için Haali kullanma.\nVideo agirsa veya çoklu ses yoksa isaretle, hafifler."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK32), LL14(L"kpi SPC/NEZplug++等のSPC出力倍率を2倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI SPC/NEZplug++ SPC output to 2x.\nThe equalizer prevents clipping.", L"Multiplicateur SPC kpi SPC/NEZplug++ : 2x.\nL'égaliseur evite la saturation.", L"Moltiplicatore SPC kpi SPC/NEZplug++ : 2x.\nL'equalizzatore evita il clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 2x.\nEl ecualizador evita el recorte.", L"kpi SPC/NEZplug++ SPC 출력 배율 2배.\n이퀄라이저가 클리핑 방지.", L"kpi SPC/NEZplug++ 的 SPC 输出倍率2倍。\n均衡器防止削波。", L"مضاعف SPC لـ kpi SPC/NEZplug++ : 2×.\nالمعادل يمنع القص.", L"Множитель SPC kpi SPC/NEZplug++ : 2x.\nЭквалайзер предотвращает клиппинг.", L"SPC-Ausgang kpi SPC/NEZplug++ : 2x.\nEqualizer verhindert Clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 2x.\nEqualizador evita clipping.", L"SPC-vermenigvuldiger kpi SPC/NEZplug++ : 2x.\nEqualizer voorkomt clipping.", L"Mnoznik SPC kpi SPC/NEZplug++ : 2x.\nKorektor zapobiega przesterowaniu.", L"kpi SPC/NEZplug++ SPC çıkış carpani 2 kat.\nEkolayzer kirpilmayi onler."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK33), LL14(L"kpi SPC/NEZplug++等のSPC出力倍率を3倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI SPC/NEZplug++ SPC output to 3x.\nThe equalizer prevents clipping.", L"Multiplicateur SPC kpi SPC/NEZplug++ : 3x.\nL'égaliseur evite la saturation.", L"Moltiplicatore SPC kpi SPC/NEZplug++ : 3x.\nL'equalizzatore evita il clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 3x.\nEl ecualizador evita el recorte.", L"kpi SPC/NEZplug++ SPC 출력 배율 3배.\n이퀄라이저가 클리핑 방지.", L"kpi SPC/NEZplug++ 的 SPC 输出倍率3倍。\n均衡器防止削波。", L"مضاعف SPC لـ kpi SPC/NEZplug++ : 3×.\nالمعادل يمنع القص.", L"Множитель SPC kpi SPC/NEZplug++ : 3x.\nЭквалайзер предотвращает клиппинг.", L"SPC-Ausgang kpi SPC/NEZplug++ : 3x.\nEqualizer verhindert Clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 3x.\nEqualizador evita clipping.", L"SPC-vermenigvuldiger kpi SPC/NEZplug++ : 3x.\nEqualizer voorkomt clipping.", L"Mnoznik SPC kpi SPC/NEZplug++ : 3x.\nKorektor zapobiega przesterowaniu.", L"kpi SPC/NEZplug++ SPC çıkış carpani 3 kat.\nEkolayzer kirpilmayi onler."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK34), LL14(L"kpi SPC/NEZplug++等のSPC出力倍率を4倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI SPC/NEZplug++ SPC output to 4x.\nThe equalizer prevents clipping.", L"Multiplicateur SPC kpi SPC/NEZplug++ : 4x.\nL'égaliseur evite la saturation.", L"Moltiplicatore SPC kpi SPC/NEZplug++ : 4x.\nL'equalizzatore evita il clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 4x.\nEl ecualizador evita el recorte.", L"kpi SPC/NEZplug++ SPC 출력 배율 4배.\n이퀄라이저가 클리핑 방지.", L"kpi SPC/NEZplug++ 的 SPC 输出倍率4倍。\n均衡器防止削波。", L"مضاعف SPC لـ kpi SPC/NEZplug++ : 4×.\nالمعادل يمنع القص.", L"Множитель SPC kpi SPC/NEZplug++ : 4x.\nЭквалайзер предотвращает клиппинг.", L"SPC-Ausgang kpi SPC/NEZplug++ : 4x.\nEqualizer verhindert Clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 4x.\nEqualizador evita clipping.", L"SPC-vermenigvuldiger kpi SPC/NEZplug++ : 4x.\nEqualizer voorkomt clipping.", L"Mnoznik SPC kpi SPC/NEZplug++ : 4x.\nKorektor zapobiega przesterowaniu.", L"kpi SPC/NEZplug++ SPC çıkış carpani 4 kat.\nEkolayzer kirpilmayi onler."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK35), LL14(L"kpi SPC/NEZplug++等のSPC出力倍率を等倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI SPC/NEZplug++ SPC output to 1x.\nThe equalizer prevents clipping.", L"Multiplicateur SPC kpi SPC/NEZplug++ : 1x.\nL'égaliseur evite la saturation.", L"Moltiplicatore SPC kpi SPC/NEZplug++ : 1x.\nL'equalizzatore evita il clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 1x.\nEl ecualizador evita el recorte.", L"kpi SPC/NEZplug++ SPC 출력 배율 1배.\n이퀄라이저가 클리핑 방지.", L"kpi SPC/NEZplug++ 的 SPC 输出倍率1倍。\n均衡器防止削波。", L"مضاعف SPC لـ kpi SPC/NEZplug++ : 1×.\nالمعادل يمنع القص.", L"Множитель SPC kpi SPC/NEZplug++ : 1x.\nЭквалайзер предотвращает клиппинг.", L"SPC-Ausgang kpi SPC/NEZplug++ : 1x.\nEqualizer verhindert Clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 1x.\nEqualizador evita clipping.", L"SPC-vermenigvuldiger kpi SPC/NEZplug++ : 1x.\nEqualizer voorkomt clipping.", L"Mnoznik SPC kpi SPC/NEZplug++ : 1x.\nKorektor zapobiega przesterowaniu.", L"kpi SPC/NEZplug++ SPC çıkış carpani 1 kat.\nEkolayzer kirpilmayi onler."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK36), LL14(L"kpi SPC/NEZplug++等のSPC出力倍率を5倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI SPC/NEZplug++ SPC output to 5x.\nThe equalizer prevents clipping.", L"Multiplicateur SPC kpi SPC/NEZplug++ : 5x.\nL'égaliseur evite la saturation.", L"Moltiplicatore SPC kpi SPC/NEZplug++ : 5x.\nL'equalizzatore evita il clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 5x.\nEl ecualizador evita el recorte.", L"kpi SPC/NEZplug++ SPC 출력 배율 5배.\n이퀄라이저가 클리핑 방지.", L"kpi SPC/NEZplug++ 的 SPC 输出倍率5倍。\n均衡器防止削波。", L"مضاعف SPC لـ kpi SPC/NEZplug++ : 5×.\nالمعادل يمنع القص.", L"Множитель SPC kpi SPC/NEZplug++ : 5x.\nЭквалайзер предотвращает клиппинг.", L"SPC-Ausgang kpi SPC/NEZplug++ : 5x.\nEqualizer verhindert Clipping.", L"Multiplicador SPC kpi SPC/NEZplug++ : 5x.\nEqualizador evita clipping.", L"SPC-vermenigvuldiger kpi SPC/NEZplug++ : 5x.\nEqualizer voorkomt clipping.", L"Mnoznik SPC kpi SPC/NEZplug++ : 5x.\nKorektor zapobiega przesterowaniu.", L"kpi SPC/NEZplug++ SPC çıkış carpani 5 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK40), LL14(L"mp3の出力倍率を等倍にします。\nイコライザー処理で音割れを抑えます。", L"Set MP3 output to 1x.\nThe equalizer prevents clipping.", L"Multiplicateur mp3 : 1x.\nL'égaliseur evite la saturation.", L"Moltiplicatore mp3 : 1x.\nL'equalizzatore evita il clipping.", L"Multiplicador mp3 : 1x.\nEl ecualizador evita el recorte.", L"mp3 출력 배율 1배.\n이퀄라이저가 클리핑 방지.", L"mp3 输出倍率1倍。\n均衡器防止削波。", L"مضاعف mp3 : 1×.\nالمعادل يمنع القص.", L"Множитель mp3 : 1x.\nЭквалайзер предотвращает клиппинг.", L"mp3-Ausgang : 1x.\nEqualizer verhindert Clipping.", L"Multiplicador mp3 : 1x.\nEqualizador evita clipping.", L"mp3-vermenigvuldiger : 1x.\nEqualizer voorkomt clipping.", L"Mnoznik mp3 : 1x.\nKorektor zapobiega przesterowaniu.", L"mp3 çıkış carpani 1 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK37), LL14(L"mp3の出力倍率を1.5倍にします。\nイコライザー処理で音割れを抑えます。", L"Set MP3 output to 1.5x.\nThe equalizer prevents clipping.", L"Multiplicateur mp3 : 1,5x.\nL'égaliseur evite la saturation.", L"Moltiplicatore mp3 : 1,5x.\nL'equalizzatore evita il clipping.", L"Multiplicador mp3 : 1,5x.\nEl ecualizador evita el recorte.", L"mp3 출력 배율 1.5배.\n이퀄라이저가 클리핑 방지.", L"mp3 输出倍率1.5倍。\n均衡器防止削波。", L"مضاعف mp3 : 1.5×.\nالمعادل يمنع القص.", L"Множитель mp3 : 1,5x.\nЭквалайзер предотвращает клиппинг.", L"mp3-Ausgang : 1,5x.\nEqualizer verhindert Clipping.", L"Multiplicador mp3 : 1,5x.\nEqualizador evita clipping.", L"mp3-vermenigvuldiger : 1,5x.\nEqualizer voorkomt clipping.", L"Mnoznik mp3 : 1,5x.\nKorektor zapobiega przesterowaniu.", L"mp3 çıkış carpani 1,5 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK38), LL14(L"mp3の出力倍率を2倍にします。\nイコライザー処理で音割れを抑えます。", L"Set MP3 output to 2x.\nThe equalizer prevents clipping.", L"Multiplicateur mp3 : 2x.\nL'égaliseur evite la saturation.", L"Moltiplicatore mp3 : 2x.\nL'equalizzatore evita il clipping.", L"Multiplicador mp3 : 2x.\nEl ecualizador evita el recorte.", L"mp3 출력 배율 2배.\n이퀄라이저가 클리핑 방지.", L"mp3 输出倍率2倍。\n均衡器防止削波。", L"مضاعف mp3 : 2×.\nالمعادل يمنع القص.", L"Множитель mp3 : 2x.\nЭквалайзер предотвращает клиппинг.", L"mp3-Ausgang : 2x.\nEqualizer verhindert Clipping.", L"Multiplicador mp3 : 2x.\nEqualizador evita clipping.", L"mp3-vermenigvuldiger : 2x.\nEqualizer voorkomt clipping.", L"Mnoznik mp3 : 2x.\nKorektor zapobiega przesterowaniu.", L"mp3 çıkış carpani 2 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK39), LL14(L"mp3の出力倍率を2.5倍にします。\nイコライザー処理で音割れを抑えます。", L"Set MP3 output to 2.5x.\nThe equalizer prevents clipping.", L"Multiplicateur mp3 : 2,5x.\nL'égaliseur evite la saturation.", L"Moltiplicatore mp3 : 2,5x.\nL'equalizzatore evita il clipping.", L"Multiplicador mp3 : 2,5x.\nEl ecualizador evita el recorte.", L"mp3 출력 배율 2.5배.\n이퀄라이저가 클리핑 방지.", L"mp3 输出倍率2.5倍。\n均衡器防止削波。", L"مضاعف mp3 : 2.5×.\nالمعادل يمنع القص.", L"Множитель mp3 : 2,5x.\nЭквалайзер предотвращает клиппинг.", L"mp3-Ausgang : 2,5x.\nEqualizer verhindert Clipping.", L"Multiplicador mp3 : 2,5x.\nEqualizador evita clipping.", L"mp3-vermenigvuldiger : 2,5x.\nEqualizer voorkomt clipping.", L"Mnoznik mp3 : 2,5x.\nKorektor zapobiega przesterowaniu.", L"mp3 çıkış carpani 2,5 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK41), LL14(L"mp3の出力倍率を3倍にします。\nイコライザー処理で音割れを抑えます。", L"Set MP3 output to 3x.\nThe equalizer prevents clipping.", L"Multiplicateur mp3 : 3x.\nL'égaliseur evite la saturation.", L"Moltiplicatore mp3 : 3x.\nL'equalizzatore evita il clipping.", L"Multiplicador mp3 : 3x.\nEl ecualizador evita el recorte.", L"mp3 출력 배율 3배.\n이퀄라이저가 클리핑 방지.", L"mp3 输出倍率3倍。\n均衡器防止削波。", L"مضاعف mp3 : 3×.\nالمعادل يمنع القص.", L"Множитель mp3 : 3x.\nЭквалайзер предотвращает клиппинг.", L"mp3-Ausgang : 3x.\nEqualizer verhindert Clipping.", L"Multiplicador mp3 : 3x.\nEqualizador evita clipping.", L"mp3-vermenigvuldiger : 3x.\nEqualizer voorkomt clipping.", L"Mnoznik mp3 : 3x.\nKorektor zapobiega przesterowaniu.", L"mp3 çıkış carpani 3 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK45), LL14(L"kpiの出力倍率を等倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI output to 1x.\nThe equalizer prevents clipping.", L"Multiplicateur kpi : 1x.\nL'égaliseur evite la saturation.", L"Moltiplicatore kpi : 1x.\nL'equalizzatore evita il clipping.", L"Multiplicador kpi : 1x.\nEl ecualizador evita el recorte.", L"kpi 출력 배율 1배.\n이퀄라이저가 클리핑 방지.", L"kpi 输出倍率1倍。\n均衡器防止削波。", L"مضاعف kpi : 1×.\nالمعادل يمنع القص.", L"Множитель kpi : 1x.\nЭквалайзер предотвращает клиппинг.", L"kpi-Ausgang : 1x.\nEqualizer verhindert Clipping.", L"Multiplicador kpi : 1x.\nEqualizador evita clipping.", L"kpi-vermenigvuldiger : 1x.\nEqualizer voorkomt clipping.", L"Mnoznik kpi : 1x.\nKorektor zapobiega przesterowaniu.", L"kpi çıkış carpani 1 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK42), LL14(L"kpiの出力倍率を2倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI output to 2x.\nThe equalizer prevents clipping.", L"Multiplicateur kpi : 2x.\nL'égaliseur evite la saturation.", L"Moltiplicatore kpi : 2x.\nL'equalizzatore evita il clipping.", L"Multiplicador kpi : 2x.\nEl ecualizador evita el recorte.", L"kpi 출력 배율 2배.\n이퀄라이저가 클리핑 방지.", L"kpi 输出倍率2倍。\n均衡器防止削波。", L"مضاعف kpi : 2×.\nالمعادل يمنع القص.", L"Множитель kpi : 2x.\nЭквалайзер предотвращает клиппинг.", L"kpi-Ausgang : 2x.\nEqualizer verhindert Clipping.", L"Multiplicador kpi : 2x.\nEqualizador evita clipping.", L"kpi-vermenigvuldiger : 2x.\nEqualizer voorkomt clipping.", L"Mnoznik kpi : 2x.\nKorektor zapobiega przesterowaniu.", L"kpi çıkış carpani 2 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK43), LL14(L"kpiの出力倍率を3倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI output to 3x.\nThe equalizer prevents clipping.", L"Multiplicateur kpi : 3x.\nL'égaliseur evite la saturation.", L"Moltiplicatore kpi : 3x.\nL'equalizzatore evita il clipping.", L"Multiplicador kpi : 3x.\nEl ecualizador evita el recorte.", L"kpi 출력 배율 3배.\n이퀄라이저가 클리핑 방지.", L"kpi 输出倍率3倍。\n均衡器防止削波。", L"مضاعف kpi : 3×.\nالمعادل يمنع القص.", L"Множитель kpi : 3x.\nЭквалайзер предотвращает клиппинг.", L"kpi-Ausgang : 3x.\nEqualizer verhindert Clipping.", L"Multiplicador kpi : 3x.\nEqualizador evita clipping.", L"kpi-vermenigvuldiger : 3x.\nEqualizer voorkomt clipping.", L"Mnoznik kpi : 3x.\nKorektor zapobiega przesterowaniu.", L"kpi çıkış carpani 3 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK44), LL14(L"kpiの出力倍率を4倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI output to 4x.\nThe equalizer prevents clipping.", L"Multiplicateur kpi : 4x.\nL'égaliseur evite la saturation.", L"Moltiplicatore kpi : 4x.\nL'equalizzatore evita il clipping.", L"Multiplicador kpi : 4x.\nEl ecualizador evita el recorte.", L"kpi 출력 배율 4배.\n이퀄라이저가 클리핑 방지.", L"kpi 输出倍率4倍。\n均衡器防止削波。", L"مضاعف kpi : 4×.\nالمعادل يمنع القص.", L"Множитель kpi : 4x.\nЭквалайзер предотвращает клиппинг.", L"kpi-Ausgang : 4x.\nEqualizer verhindert Clipping.", L"Multiplicador kpi : 4x.\nEqualizador evita clipping.", L"kpi-vermenigvuldiger : 4x.\nEqualizer voorkomt clipping.", L"Mnoznik kpi : 4x.\nKorektor zapobiega przesterowaniu.", L"kpi çıkış carpani 4 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK46), LL14(L"kpiの出力倍率を5倍にします。\nイコライザー処理で音割れを抑えます。", L"Set KPI output to 5x.\nThe equalizer prevents clipping.", L"Multiplicateur kpi : 5x.\nL'égaliseur evite la saturation.", L"Moltiplicatore kpi : 5x.\nL'equalizzatore evita il clipping.", L"Multiplicador kpi : 5x.\nEl ecualizador evita el recorte.", L"kpi 출력 배율 5배.\n이퀄라이저가 클리핑 방지.", L"kpi 输出倍率5倍。\n均衡器防止削波。", L"مضاعف kpi : 5×.\nالمعادل يمنع القص.", L"Множитель kpi : 5x.\nЭквалайзер предотвращает клиппинг.", L"kpi-Ausgang : 5x.\nEqualizer verhindert Clipping.", L"Multiplicador kpi : 5x.\nEqualizador evita clipping.", L"kpi-vermenigvuldiger : 5x.\nEqualizer voorkomt clipping.", L"Mnoznik kpi : 5x.\nKorektor zapobiega przesterowaniu.", L"kpi çıkış carpani 5 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_WA1), LL14(L"Winamp/XMPlay/AIMPの出力倍率を等倍にします。\nイコライザー処理で音割れを抑えます。", L"Set Winamp/XMPlay/AIMP output to 1x.\nThe equalizer prevents clipping.", L"Multiplicateur Winamp/XMPlay/AIMP : 1x.\nL'égaliseur evite la saturation.", L"Moltiplicatore Winamp/XMPlay/AIMP : 1x.\nL'equalizzatore evita il clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 1x.\nEl ecualizador evita el recorte.", L"Winamp/XMPlay/AIMP 출력 배율 1배.\n이퀄라이저가 클리핑 방지.", L"Winamp/XMPlay/AIMP 输出倍率1倍。\n均衡器防止削波。", L"مضاعف Winamp/XMPlay/AIMP : 1×.\nالمعادل يمنع القص.", L"Множитель Winamp/XMPlay/AIMP : 1x.\nЭквалайзер предотвращает клиппинг.", L"Winamp/XMPlay/AIMP-Ausgang : 1x.\nEqualizer verhindert Clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 1x.\nEqualizador evita clipping.", L"Winamp/XMPlay/AIMP-vermenigvuldiger : 1x.\nEqualizer voorkomt clipping.", L"Mnoznik Winamp/XMPlay/AIMP : 1x.\nKorektor zapobiega przesterowaniu.", L"Winamp/XMPlay/AIMP çıkış carpani 1 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_WA2), LL14(L"Winamp/XMPlay/AIMPの出力倍率を2倍にします。\nイコライザー処理で音割れを抑えます。", L"Set Winamp/XMPlay/AIMP output to 2x.\nThe equalizer prevents clipping.", L"Multiplicateur Winamp/XMPlay/AIMP : 2x.\nL'égaliseur evite la saturation.", L"Moltiplicatore Winamp/XMPlay/AIMP : 2x.\nL'equalizzatore evita il clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 2x.\nEl ecualizador evita el recorte.", L"Winamp/XMPlay/AIMP 출력 배율 2배.\n이퀄라이저가 클리핑 방지.", L"Winamp/XMPlay/AIMP 输出倍率2倍。\n均衡器防止削波。", L"مضاعف Winamp/XMPlay/AIMP : 2×.\nالمعادل يمنع القص.", L"Множитель Winamp/XMPlay/AIMP : 2x.\nЭквалайзер предотвращает клиппинг.", L"Winamp/XMPlay/AIMP-Ausgang : 2x.\nEqualizer verhindert Clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 2x.\nEqualizador evita clipping.", L"Winamp/XMPlay/AIMP-vermenigvuldiger : 2x.\nEqualizer voorkomt clipping.", L"Mnoznik Winamp/XMPlay/AIMP : 2x.\nKorektor zapobiega przesterowaniu.", L"Winamp/XMPlay/AIMP çıkış carpani 2 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_WA3), LL14(L"Winamp/XMPlay/AIMPの出力倍率を3倍にします。\nイコライザー処理で音割れを抑えます。", L"Set Winamp/XMPlay/AIMP output to 3x.\nThe equalizer prevents clipping.", L"Multiplicateur Winamp/XMPlay/AIMP : 3x.\nL'égaliseur evite la saturation.", L"Moltiplicatore Winamp/XMPlay/AIMP : 3x.\nL'equalizzatore evita il clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 3x.\nEl ecualizador evita el recorte.", L"Winamp/XMPlay/AIMP 출력 배율 3배.\n이퀄라이저가 클리핑 방지.", L"Winamp/XMPlay/AIMP 输出倍率3倍。\n均衡器防止削波。", L"مضاعف Winamp/XMPlay/AIMP : 3×.\nالمعادل يمنع القص.", L"Множитель Winamp/XMPlay/AIMP : 3x.\nЭквалайзер предотвращает клиппинг.", L"Winamp/XMPlay/AIMP-Ausgang : 3x.\nEqualizer verhindert Clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 3x.\nEqualizador evita clipping.", L"Winamp/XMPlay/AIMP-vermenigvuldiger : 3x.\nEqualizer voorkomt clipping.", L"Mnoznik Winamp/XMPlay/AIMP : 3x.\nKorektor zapobiega przesterowaniu.", L"Winamp/XMPlay/AIMP çıkış carpani 3 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_WA4), LL14(L"Winamp/XMPlay/AIMPの出力倍率を4倍にします。\nイコライザー処理で音割れを抑えます。", L"Set Winamp/XMPlay/AIMP output to 4x.\nThe equalizer prevents clipping.", L"Multiplicateur Winamp/XMPlay/AIMP : 4x.\nL'égaliseur evite la saturation.", L"Moltiplicatore Winamp/XMPlay/AIMP : 4x.\nL'equalizzatore evita il clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 4x.\nEl ecualizador evita el recorte.", L"Winamp/XMPlay/AIMP 출력 배율 4배.\n이퀄라이저가 클리핑 방지.", L"Winamp/XMPlay/AIMP 输出倍率4倍。\n均衡器防止削波。", L"مضاعف Winamp/XMPlay/AIMP : 4×.\nالمعادل يمنع القص.", L"Множитель Winamp/XMPlay/AIMP : 4x.\nЭквалайзер предотвращает клиппинг.", L"Winamp/XMPlay/AIMP-Ausgang : 4x.\nEqualizer verhindert Clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 4x.\nEqualizador evita clipping.", L"Winamp/XMPlay/AIMP-vermenigvuldiger : 4x.\nEqualizer voorkomt clipping.", L"Mnoznik Winamp/XMPlay/AIMP : 4x.\nKorektor zapobiega przesterowaniu.", L"Winamp/XMPlay/AIMP çıkış carpani 4 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_WA5), LL14(L"Winamp/XMPlay/AIMPの出力倍率を5倍にします。\nイコライザー処理で音割れを抑えます。", L"Set Winamp/XMPlay/AIMP output to 5x.\nThe equalizer prevents clipping.", L"Multiplicateur Winamp/XMPlay/AIMP : 5x.\nL'égaliseur evite la saturation.", L"Moltiplicatore Winamp/XMPlay/AIMP : 5x.\nL'equalizzatore evita il clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 5x.\nEl ecualizador evita el recorte.", L"Winamp/XMPlay/AIMP 출력 배율 5배.\n이퀄라이저가 클리핑 방지.", L"Winamp/XMPlay/AIMP 输出倍率5倍。\n均衡器防止削波。", L"مضاعف Winamp/XMPlay/AIMP : 5×.\nالمعادل يمنع القص.", L"Множитель Winamp/XMPlay/AIMP : 5x.\nЭквалайзер предотвращает клиппинг.", L"Winamp/XMPlay/AIMP-Ausgang : 5x.\nEqualizer verhindert Clipping.", L"Multiplicador Winamp/XMPlay/AIMP : 5x.\nEqualizador evita clipping.", L"Winamp/XMPlay/AIMP-vermenigvuldiger : 5x.\nEqualizer voorkomt clipping.", L"Mnoznik Winamp/XMPlay/AIMP : 5x.\nKorektor zapobiega przesterowaniu.", L"Winamp/XMPlay/AIMP çıkış carpani 5 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_CE1), LL14(L"CEmuの出力倍率を等倍にします。\nイコライザー処理で音割れを抑えます。", L"Set CEmu output to 1x.\nThe equalizer prevents clipping.", L"Multiplicateur CEmu : 1x.\nL'égaliseur evite la saturation.", L"Moltiplicatore CEmu : 1x.\nL'equalizzatore evita il clipping.", L"Multiplicador CEmu : 1x.\nEl ecualizador evita el recorte.", L"CEmu 출력 배율 1배.\n이퀄라이저가 클리핑 방지.", L"CEmu 输出倍率1倍。\n均衡器防止削波。", L"مضاعف CEmu : 1×.\nالمعادل يمنع القص.", L"Множитель CEmu : 1x.\nЭквалайзер предотвращает клиппинг.", L"CEmu-Ausgang : 1x.\nEqualizer verhindert Clipping.", L"Multiplicador CEmu : 1x.\nEqualizador evita clipping.", L"CEmu-vermenigvuldiger : 1x.\nEqualizer voorkomt clipping.", L"Mnoznik CEmu : 1x.\nKorektor zapobiega przesterowaniu.", L"CEmu çıkış carpani 1 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_CE2), LL14(L"CEmuの出力倍率を2倍にします。\nイコライザー処理で音割れを抑えます。", L"Set CEmu output to 2x.\nThe equalizer prevents clipping.", L"Multiplicateur CEmu : 2x.\nL'égaliseur evite la saturation.", L"Moltiplicatore CEmu : 2x.\nL'equalizzatore evita il clipping.", L"Multiplicador CEmu : 2x.\nEl ecualizador evita el recorte.", L"CEmu 출력 배율 2배.\n이퀄라이저가 클리핑 방지.", L"CEmu 输出倍率2倍。\n均衡器防止削波。", L"مضاعف CEmu : 2×.\nالمعادل يمنع القص.", L"Множитель CEmu : 2x.\nЭквалайзер предотвращает клиппинг.", L"CEmu-Ausgang : 2x.\nEqualizer verhindert Clipping.", L"Multiplicador CEmu : 2x.\nEqualizador evita clipping.", L"CEmu-vermenigvuldiger : 2x.\nEqualizer voorkomt clipping.", L"Mnoznik CEmu : 2x.\nKorektor zapobiega przesterowaniu.", L"CEmu çıkış carpani 2 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_CE3), LL14(L"CEmuの出力倍率を3倍にします。\nイコライザー処理で音割れを抑えます。", L"Set CEmu output to 3x.\nThe equalizer prevents clipping.", L"Multiplicateur CEmu : 3x.\nL'égaliseur evite la saturation.", L"Moltiplicatore CEmu : 3x.\nL'equalizzatore evita il clipping.", L"Multiplicador CEmu : 3x.\nEl ecualizador evita el recorte.", L"CEmu 출력 배율 3배.\n이퀄라이저가 클리핑 방지.", L"CEmu 输出倍率3倍。\n均衡器防止削波。", L"مضاعف CEmu : 3×.\nالمعادل يمنع القص.", L"Множитель CEmu : 3x.\nЭквалайзер предотвращает клиппинг.", L"CEmu-Ausgang : 3x.\nEqualizer verhindert Clipping.", L"Multiplicador CEmu : 3x.\nEqualizador evita clipping.", L"CEmu-vermenigvuldiger : 3x.\nEqualizer voorkomt clipping.", L"Mnoznik CEmu : 3x.\nKorektor zapobiega przesterowaniu.", L"CEmu çıkış carpani 3 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_CE4), LL14(L"CEmuの出力倍率を4倍にします。\nイコライザー処理で音割れを抑えます。", L"Set CEmu output to 4x.\nThe equalizer prevents clipping.", L"Multiplicateur CEmu : 4x.\nL'égaliseur evite la saturation.", L"Moltiplicatore CEmu : 4x.\nL'equalizzatore evita il clipping.", L"Multiplicador CEmu : 4x.\nEl ecualizador evita el recorte.", L"CEmu 출력 배율 4배.\n이퀄라이저가 클리핑 방지.", L"CEmu 输出倍率4倍。\n均衡器防止削波。", L"مضاعف CEmu : 4×.\nالمعادل يمنع القص.", L"Множитель CEmu : 4x.\nЭквалайзер предотвращает клиппинг.", L"CEmu-Ausgang : 4x.\nEqualizer verhindert Clipping.", L"Multiplicador CEmu : 4x.\nEqualizador evita clipping.", L"CEmu-vermenigvuldiger : 4x.\nEqualizer voorkomt clipping.", L"Mnoznik CEmu : 4x.\nKorektor zapobiega przesterowaniu.", L"CEmu çıkış carpani 4 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_CE5), LL14(L"CEmuの出力倍率を5倍にします。\nイコライザー処理で音割れを抑えます。", L"Set CEmu output to 5x.\nThe equalizer prevents clipping.", L"Multiplicateur CEmu : 5x.\nL'égaliseur evite la saturation.", L"Moltiplicatore CEmu : 5x.\nL'equalizzatore evita il clipping.", L"Multiplicador CEmu : 5x.\nEl ecualizador evita el recorte.", L"CEmu 출력 배율 5배.\n이퀄라이저가 클리핑 방지.", L"CEmu 输出倍率5倍。\n均衡器防止削波。", L"مضاعف CEmu : 5×.\nالمعادل يمنع القص.", L"Множитель CEmu : 5x.\nЭквалайзер предотвращает клиппинг.", L"CEmu-Ausgang : 5x.\nEqualizer verhindert Clipping.", L"Multiplicador CEmu : 5x.\nEqualizador evita clipping.", L"CEmu-vermenigvuldiger : 5x.\nEqualizer voorkomt clipping.", L"Mnoznik CEmu : 5x.\nKorektor zapobiega przesterowaniu.", L"CEmu çıkış carpani 5 kat.\nEkolayzer kirpilmayi onler"));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK47), LL14(L"mp3のデコーダをオリジナルのデコーダを使わずに、独自で使ったデコーダを使う。\nエラーなどで演奏できないときにチェック入れて下さい。\nまた独自で正常にならない時ははずして下さい。", L"Use custom mp3 decoder instead of original.\nCheck if playback fails.\nUncheck if custom causes issues.", L"Utiliser le decodeur mp3 personnalise.\nCochez si la lecture echoue.\nDecochez s'il pose probleme.", L"Usa decodificatore mp3 personalizzato.\nSpunta se la riproduzione fallisce.\nTogli se causa problemi.", L"Usar decodificador mp3 personalizado.\nMarca si falla la reproducción.\nDesmarca si causa problemas.", L"mp3를 원본이 아닌 자체 디코더로 재생합니다.\n오류로 재생되지 않을 때 체크하세요.\n자체 디코더가 정상이 아니면 해제하세요.", L"不使用原始解码器，改用自定义 mp3 解码器。\n因错误无法播放时请勾选。\n自定义解码器异常时请取消勾选。", L"استخدام فك mp3 مخصص.\nحدّد عند فشل التشغيل.\nألغِ إن سبب مشاكل.", L"Использовать свой mp3-декодер.\nОтметьте при сбое воспроизведения.\nСнимите, если мешает.", L"Eigenen mp3-Decoder nutzen.\nAnhaken bei Fehlern.\nAb wenn Probleme.", L"Usar decodificador mp3 proprio.\nMarque se falhar.\nDesmarque se der problema.", L"Eigen mp3-decoder gebruiken.\nAanvinken bij fouten.\nUit bij problemen.", L"Uzyj wlasnego dekodera mp3.\nZaznacz przy bledach.\nOdznacz gdy szkodzi.", L"Ozel mp3 kod cozucu kullan.\nÇalma hatasinda isaretle.\nSorun cikarirsa kaldir."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK48), LL14(L"複数音声のある動画を再生する時に、再生前に\n音声ストリームの選択画面を表示します。\n通常ストリーム1がメインとして使われ、ストリーム2以降はコメンタリや英語音声などに使われています。", L"When playing a video with multiple audio tracks,\nthe audio stream selection screen is shown before playback.\nStream 1 is usually the main one; stream 2 onward are for commentary, English audio, etc.", L"Lors de la lecture d'une video a plusieurs pistes audio,\nl'écran de sélection de piste s'affiche avant la lecture.\nLa piste 1 est généralement la principale ; les pistes 2 et suivantes servent au commentaire, à l'anglais, etc.", L"Quando riproduci un video con piu tracce audio,\nprima della riproduzione appare la schermata di scelta della traccia.\nLa traccia 1 e di solito la principale; dalla 2 in poi per commento, inglese, ecc.", L"Al reproducir un video con varias pistas de audio,\nse muestra la pantalla de selección de pista antes de reproducir.\nLa pista 1 suele ser la principal; de la 2 en adelante para comentario, ingles, etc.", L"다중 음성 동영상 재생 전\n음성 스트림 선택 화면을 표시합니다.\n보통 스트림 1이 메인, 스트림 2 이후는 해설이나 영어 음성 등에 사용됩니다.", L"播放多音轨视频前\n显示音轨选择界面。\n通常音轨1为主音轨，音轨2及以后用于解说或英语音频等。", L"عند تشغيل فيديو متعدد المسارات الصوتية،\nتظهر شاشة اختيار مسار الصوت قبل التشغيل.\nالمسار 1 عادةً هو الرئيسي؛ والمسار 2 وما بعده للتعليق والصوت الإنجليزي وغيره.", L"При воспроизведении видео с несколькими аудиодорожками\nперед началом показывается экран выбора аудиодорожки.\nДорожка 1 обычно основная; дорожка 2 и далее — для комментариев, английской озвучки и т. п.", L"Beim Abspielen eines Videos mit mehreren Audiospuren\nwird vor der Wiedergabe die Spurauswahl angezeigt.\nSpur 1 ist meist die Hauptspur; Spur 2 und weitere für Kommentar, englischen Ton usw.", L"Ao reproduzir um video com varias faixas de audio,\na tela de selecao de faixa aparece antes da reprodução.\nA faixa 1 costuma ser a principal; da 2 em diante para comentario, ingles, etc.", L"Bij het afspelen van een video met meerdere audiosporen\nverschijnt voor het afspelen het spoorkeuzescherm.\nSpoor 1 is meestal het hoofdspoor; spoor 2 en verder voor commentaar, Engels, enz.", L"Podczas odtwarzania wideo z wieloma sciezkami audio\nprzed odtwarzaniem pojawia sie ekran wyboru sciezki.\nSciezka 1 to zwykle glowna; sciezka 2 i dalsze do komentarza, angielskiego itp.", L"Coklu sesli videoda çalmadan once\nses akisi seçimini göster.\n1 genelde ana; 2+ yorum/Ingilizce."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK49), LL14(L"対応しているkpiを24bit(ハイレゾ)で再生します。\n通常は16bitですが、まれに対応しているものがあります。\n音割れについては考慮されていないため、spcなど倍率を上げないといけないものは気をつけて下さい。", L"Play supported kpi at 24bit (hi-res).\nUsually 16bit, but some rarely support it.\nClipping is not considered, so be careful with formats needing higher gain such as spc.", L"Lire les kpi compatibles en 24 bits (haute resolution).\nHabituellement 16 bits, mais certains le prennent en charge.\nLe clipping n'est pas gere : attention aux formats a fort gain comme spc.", L"Riproduci i kpi supportati a 24 bit (alta risoluzione).\nDi solito 16 bit, ma alcuni lo supportano.\nIl clipping non e gestito: attenzione ai formati con gain alto come spc.", L"Reproducir los kpi compatibles a 24 bits (alta resolucion).\nNormalmente 16 bits, pero algunos lo admiten.\nNo hay proteccion contra clipping: cuidado con formatos de mayor ganancia como spc.", L"지원하는 kpi를 24bit(하이레조)로 재생합니다.\n보통은 16bit이지만 드물게 지원하는 것이 있습니다.\n음 깨짐은 고려되지 않으므로 spc 등 배율을 올려야 하는 것은 주의하세요.", L"以24bit（高解析度）播放支持的kpi。\n通常为16bit，偶尔有支持的。\n未考虑削波，spc等需要提高倍率的请注意。", L"تشغيل ملفات kpi المدعومة بدقة 24 بت (فائقة الدقة).\nعادةً تكون 16 بت، لكن بعضها يدعمها.\nلا يُراعى تقطيع الصوت، فانتبه للأنواع التي تحتاج رفع المضاعف مثل spc.", L"Воспроизведение поддерживаемых kpi в 24 бита (Hi-Res).\nОбычно 16 бит, но некоторые поддерживают.\nКлиппинг не учитывается — осторожно с форматами, требующими усиления, например spc.", L"Unterstutzte kpi in 24 Bit (Hi-Res) abspielen.\nUblich sind 16 Bit, manche unterstutzen mehr.\nClipping wird nicht berucksichtigt: Vorsicht bei Formaten mit hoher Verstarkung wie spc.", L"Reproduzir os kpi suportados em 24 bits (alta resolucao).\nNormalmente 16 bits, mas alguns suportam.\nO clipping não e tratado: cuidado com formatos de ganho alto como spc.", L"Ondersteunde kpi in 24 bit (hi-res) afspelen.\nMeestal 16 bit, maar sommige ondersteunen het.\nClipping wordt niet meegerekend: let op formaten met hoge versterking zoals spc.", L"Odtwarzaj obslugiwane kpi w 24 bitach (hi-res).\nZwykle 16 bitow, ale niektore to obsluguja.\nPrzesterowanie nie jest uwzgledniane: uwaga na formaty o wysokim wzmocnieniu jak spc.", L"Desteklenen kpi'yi 24 bit (yuksek cozunurluk) calar.\nGenelde 16 bittir, nadiren destekleyenler var.\nKirpilma dikkate alinmaz; spc gibi carpani artirmak gerekenlere dikkat edin."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK51), LL14(L"対応しているkpiを32bit(ハイレゾ)で再生します。\n通常は16bitですが、まれに対応しているものがあります。\n音割れについては考慮されていないため、spcなど倍率を上げないといけないものは気をつけて下さい。", L"Play supported kpi at 32bit (hi-res).\nUsually 16bit, but some rarely support it.\nClipping is not considered, so be careful with formats needing higher gain such as spc.", L"Lire les kpi compatibles en 32 bits (haute resolution).\nHabituellement 16 bits, mais certains le prennent en charge.\nLe clipping n'est pas gere : attention aux formats a fort gain comme spc.", L"Riproduci i kpi supportati a 32 bit (alta risoluzione).\nDi solito 16 bit, ma alcuni lo supportano.\nIl clipping non e gestito: attenzione ai formati con gain alto come spc.", L"Reproducir los kpi compatibles a 32 bits (alta resolucion).\nNormalmente 16 bits, pero algunos lo admiten.\nNo hay proteccion contra clipping: cuidado con formatos de mayor ganancia como spc.", L"지원하는 kpi를 32bit(하이레조)로 재생합니다.\n보통은 16bit이지만 드물게 지원하는 것이 있습니다.\n음 깨짐은 고려되지 않으므로 spc 등 배율을 올려야 하는 것은 주의하세요.", L"以32bit（高解析度）播放支持的kpi。\n通常为16bit，偶尔有支持的。\n未考虑削波，spc等需要提高倍率的请注意。", L"تشغيل ملفات kpi المدعومة بدقة 32 بت (فائقة الدقة).\nعادةً تكون 16 بت، لكن بعضها يدعمها.\nلا يُراعى تقطيع الصوت، فانتبه للأنواع التي تحتاج رفع المضاعف مثل spc.", L"Воспроизведение поддерживаемых kpi в 32 бита (Hi-Res).\nОбычно 16 бит, но некоторые поддерживают.\nКлиппинг не учитывается — осторожно с форматами, требующими усиления, например spc.", L"Unterstutzte kpi in 32 Bit (Hi-Res) abspielen.\nUblich sind 16 Bit, manche unterstutzen mehr.\nClipping wird nicht berucksichtigt: Vorsicht bei Formaten mit hoher Verstarkung wie spc.", L"Reproduzir os kpi suportados em 32 bits (alta resolucao).\nNormalmente 16 bits, mas alguns suportam.\nO clipping não e tratado: cuidado com formatos de ganho alto como spc.", L"Ondersteunde kpi in 32 bit (hi-res) afspelen.\nMeestal 16 bit, maar sommige ondersteunen het.\nClipping wordt niet meegerekend: let op formaten met hoge versterking zoals spc.", L"Odtwarzaj obslugiwane kpi w 32 bitach (hi-res).\nZwykle 16 bitow, ale niektore to obsluguja.\nPrzesterowanie nie jest uwzgledniane: uwaga na formaty o wysokim wzmocnieniu jak spc.", L"Desteklenen kpi'yi 32 bit (yuksek cozunurluk) calar.\nGenelde 16 bittir, nadiren destekleyenler var.\nKirpilma dikkate alinmaz; spc gibi carpani artirmak gerekenlere dikkat edin."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK50), LL14(L"m4aを内蔵エンジンで演奏します。", L"Play m4a with built-in engine.", L"Lire m4a avec le moteur integre.", L"Riproduci m4a con motore integrato.", L"Reproducir m4a con motor integrado.", L"m4a를 내장 엔진으로 재생.", L"使用内置引擎播放 m4a。", L"تشغيل m4a بالمحرك المدمج.", L"Воспроизводить m4a встроенным движком.", L"m4a mit eingebauter Engine abspielen.", L"Reproduzir m4a com motor integrado.", L"m4a afspelen met ingebouwde engine.", L"Odtwarzaj m4a wbudowanym silnikiem.", L"m4a'yi dahili motorla cal."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK52), LL14(L"スペアナの表示モードを切り替えます", L"Switch spectrum analyzer display mode", L"Changer le mode d'affichage du spectre", L"Cambia modalità visualizzazione spettro", L"Cambiar modo de visualización del espectro", L"스펙트럼 분석기 표시 모드 전환", L"切换频谱分析仪显示模式", L"تبديل وضع عرض محلل الطيف", L"Переключить режим отображения спектра", L"Spektrum-Anzeigemodus wechseln", L"Alternar modo de exibição do espectro", L"Spectrumweergavemodus wisselen", L"Przelacz tryb wyświetlania spektrum", L"Spektrum gösterim modunu degistir"));
	m_tooltip.AddTool(GetDlgItem(IDC_COMBO_LANG), LL14(L"UI表示言語を切り替えます。\n設定を保存して再起動後に反映されます。", L"Switch UI language.\nTakes effect after saving and restarting.", L"Changer la langue de l'interface.\nPrend effet après enregistrement et redémarrage.", L"Cambia lingua interfaccia.\nEffetto dopo salvataggio e riavvio.", L"Cambiar idioma de la interfaz.\nEfectivo tras guardar y reiniciar.", L"UI 표시 언어 전환.\n저장 후 재시작 시 적용.", L"切换界面语言。\n保存并重启后生效。", L"تبديل لغة الواجهة.\nيسري بعد الحفظ وإعادة التشغيل.", L"Сменить язык интерфейса.\nПосле сохранения и перезапуска.", L"UI-Sprache wechseln.\nNach Speichern und Neustart wirksam.", L"Alterar idioma da interface.\nApos salvar e reiniciar.", L"UI-taal wijzigen.\nNa opslaan en herstarten.", L"Zmien jezyk interfejsu.\nPo zapisaniu i restarcie.", L"Arayuz dilini degistir.\nKaydet ve yeniden başlat sonrasi gecerli."));
	m_tooltip.AddTool(GetDlgItem(IDC_COMBO3), LL14(L"再生するサンプルレートを設定します。\nサウンドカードが対応していない場合自動的に再生時対応上限まで下げます。", L"Set playback sample rate.\nAuto-lowers if sound card unsupported.", L"Regler la frequence d'echantillonnage.\nReduit automatiquement si la carte son ne supporte pas.", L"Imposta frequenza di campionamento.\nRiduce automaticamente se non supportata.", L"Ajustar frecuencia de muestreo.\nReduce automaticamente si no es compatible.", L"재생 샘플레이트 설정.\n사운드카드 미지원 시 자동으로 낮춤.", L"设置播放采样率。\n声卡不支持时自动降至上限。", L"تعيين معدل العينات.\nيُخفض تلقائياً إذا لم تدعمه البطاقة.", L"Задать частоту дискретизации.\nАвтопонижение, если карта не поддерживает.", L"Wiedergabe-Samplerate einstellen.\nAutomatisch reduzieren bei Nichtunterstutzung.", L"Definir taxa de amostragem.\nReduz automaticamente se não suportada.", L"Afspeelfrequentie instellen.\nAutomatisch verlagen indien niet ondersteund.", L"Ustaw czestotliwosc probkowania.\nAuto-obnizanie gdy karta nie obsluguje.", L"Örnekleme hizini ayarla.\nSes karti desteklemezse otomatik dusurur."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_UPSCALE), LL14(L"設定したサンプルレート・ビット深度・チャンネルでDirectSoundに出力します。\nオフにするとソース形式のまま出力します。", L"Output to DirectSound at configured rate, bit depth, and channels.\nOff keeps the source format.", L"Sortie DirectSound au debit / bits / canaux configures.\nDesactive = format source.", L"Uscita DirectSound con frequenza, bit e canali impostati.\nSpento = formato sorgente.", L"Salida DirectSound con frecuencia, bits y canales configurados.\nApagado = formato de origen.", L"설정한 샘플레이트·비트·채널로 DirectSound 출력.\n끄면 소스 형식 유지.", L"按设置的采样率、位深和声道输出到 DirectSound。\n关闭则保持源格式。", L"إخراج DirectSound بالمعدل والبت والقنوات المضبوطة.\nإيقاف = تنسيق المصدر.", L"Вывод в DirectSound с заданной частотой, битностью и каналами.\nВыкл. — формат источника.", L"Ausgabe an DirectSound mit eingestellter Rate, Bittiefe und Kanalen.\nAus = Quellformat.", L"Saída DirectSound com taxa, bits e canais configurados.\nDesligado = formato da fonte.", L"DirectSound-uitvoer met ingestelde rate, bits en kanalen.\nUit = bronformaat.", L"Wyjscie DirectSound z ustawiona czestotliwoscia, bitami i kanalami.\nWyl. = format zrodla.", L"Ayarlanan hiz, bit ve kanallarla DirectSound cikisi.\nKapalı = kaynak bicimi."));
	m_tooltip.AddTool(GetDlgItem(IDC_SLIDER_SURROUND), LL14(L"サラウンド効き目 0=オフ〜100。LRでもマトリクス／位相で展開しやすくし、多ch時はリアを強調します。", L"Surround amount 0=off..100. Matrix/phase for LR expanders; boosts rears on multi-ch.", L"Niveau surround 0=off..100.", L"Intensita surround 0=off..100.", L"Intensidad surround 0=off..100.", L"서라운드 세기 0=끔..100.", L"环绕量 0=关..100。", L"مقدار المحيطي 0=إيقاف..100.", L"Уровень surround 0=выкл..100.", L"Surround-Staerke 0=aus..100.", L"Intensidade surround 0=off..100.", L"Surround-sterkte 0=uit..100.", L"Sila surround 0=wyl..100.", L"Surround seviyesi 0=kapalı..100."));
	m_tooltip.AddTool(GetDlgItem(IDC_COMBO_SPEAKER), LL14(L"アップスケール時の出力チャンネル配置（2ch / 2.1 / 4ch / 5.1 / 7.1 / マッピングなし）を選びます。マッピングなしはソースのチャンネル数のまま、レート・ビット深度のみ変換します。", L"Speaker layout when upscaling (2ch / 2.1 / 4ch / 5.1 / 7.1 / no mapping). No mapping keeps source channel count; only rate and bit depth change.", L"Disposition haut-parleurs en upscaling (2ch / 2.1 / 4ch / 5.1 / 7.1 / sans mappage). Sans mappage : meme nombre de canaux, seuls debit et bits changent.", L"Layout altoparlanti (2ch / 2.1 / 4ch / 5.1 / 7.1 / nessun mapping). Nessun mapping: stessi canali, solo frequenza e bit.", L"Disposicion de altavoces (2ch / 2.1 / 4ch / 5.1 / 7.1 / sin mapeo). Sin mapeo: mismos canales; solo tasa y bits.", L"업스케일 시 스피커(2ch/2.1/4ch/5.1/7.1/매핑 없음). 매핑 없음은 소스 채널 수 유지, 레이트·비트만 변환.", L"升频时的扬声器布局（含不映射声道）。不映射则保持源声道数，仅转换采样率与位深。", L"تخطيط السماعات مع خيار بدون تعيين. بدون تعيين: نفس عدد القنوات؛ تغيير المعدل والبت فقط.", L"Раскладка каналов при апскейле; «без маппинга» сохраняет число каналов источника, меняются только частота и битность.", L"Lautsprecher-Layout; „kein Mapping“ behalt Kanalzahl, nur Rate/Bits.", L"Layout de altifalante; sem mapeamento mantem canais da fonte, so taxa e bits.", L"Luidsprekerindeling; geen mapping behoudt bronkanalen, alleen rate en bits.", L"Uklad kanalow; bez mapowania = ta sama liczba kanalow, zmiana tylko czestotliwosci i bitow.", L"Hoparlor duzeni; esleme yok kaynak kanal sayisini korur, yalnizca hiz ve bit derinligi değişir."));
	m_tooltip.AddTool(GetDlgItem(IDC_COMBO4), LL14(L"スペアナで表示する表示方法を選択します。\n使う時は横のチェックボックスにチェックを入れてください\n音階：88鍵盤として表示します\n周波数帯：周波数として表示します\n標準：既定の見やすい形のスペアナで表示します", L"Select spectrum display.\nCheck the box to use.\nScale: 88-key piano\nFreq band: frequency view\nStandard: default spectrum", L"Choisir l'affichage du spectre.\nCochez la case pour activer.\nGamme : clavier 88 touches\nBandes : frequences\nStandard : spectre par défaut", L"Scegli visualizzazione spettro.\nSpunta la casella per usare.\nScale : tastiera 88 tasti\nBande : frequenze\nStandard : spettro predefinito", L"Elegir visualización del espectro.\nMarca la casilla para usar.\nEscala : piano 88 teclas\nBandas : frecuencias\nEstandar : espectro predeterminado", L"스펙트럼 표시 방식 선택.\n사용 시 옆 체크박스 선택.\n음계: 88건반\n주파수대: 주파수\n표준: 기본 스펙트럼", L"选择频谱显示方式。\n使用时请勾选旁边复选框。\n音阶：88键\n频段：频率\n标准：默认频谱", L"اختر عرض الطيف.\nحدّد المربع للاستخدام.\nسلم : 88 مفتاحاً\nنطاق : تردد\nقياسي : الطيف الافتراضي", L"Выбрать отображение спектра.\nОтметьте флажок для включения.\nГамма: 88 клавиш\nПолосы: частоты\nСтандарт: обычный спектр", L"Spektrum-Anzeige wählen.\nKastchen ankreuzen zum Aktivieren.\nTonleiter: 88 Tasten\nBanden: Frequenzen\nStandard: Default-Spektrum", L"Escolher exibição do espectro.\nMarque a caixa para usar.\nEscala: 88 teclas\nBandas: frequencias\nPadrao: espectro padrao", L"Spectrumweergave kiezen.\nVink aan om te gebruiken.\nToonladder: 88 toetsen\nBanden: frequenties\nStandaard: standaardspectrum", L"Wybierz wyświetlanie widma.\nZaznacz pole aby uzyc.\nSkala: 88 klawiszy\nPasma: czestotliwosci\nStandard: domyslne widmo", L"Spektrum gösterimini seç.\nKullanmak için kutuyu isaretle.\nDizi: 88 tus\nBant: frekans\nStandart: varsayilan spektrum"));
	m_tooltip.AddTool(GetDlgItem(IDC_BUTTON1), LL14(L"碧の軌跡用のt_bgm._dtを設定します。", L"Set t_bgm._dt for Ao no Kiseki.", L"Definir t_bgm._dt pour Ao no Kiseki.", L"Imposta t_bgm._dt per Ao no Kiseki.", L"Establecer t_bgm._dt para Ao no Kiseki.", L"Ao no Kiseki용 t_bgm._dt 설정.", L"设置碧之轨迹的 t_bgm._dt。", L"تعيين t_bgm._dt لـ Ao no Kiseki.", L"Задать t_bgm._dt для Ao no Kiseki.", L"t_bgm._dt für Ao no Kiseki festlegen.", L"Definir t_bgm._dt para Ao no Kiseki.", L"t_bgm._dt instellen voor Ao no Kiseki.", L"Ustaw t_bgm._dt dla Ao no Kiseki.", L"Ao no Kiseki için t_bgm._dt ayarla"));
	m_tooltip.AddTool(GetDlgItem(IDCANCEL5), LL14(
		L"関連付けに追加します（音声・動画・プレイリスト）。\nwin10以降は「アプリで開く」候補への登録が主です。既定変更はOS側の設定が必要なことがあります。",
		L"Add file associations (audio, video, playlists).\nOn Win10+ this mainly registers as an Open With candidate; default may need OS settings.",
		L"Ajouter des associations (audio, video, listes).\nSous Win10+ surtout candidat Ouvrir avec.",
		L"Aggiunge associazioni (audio, video, playlist).\nSu Win10+ soprattutto Apri con.",
		L"Anade asociaciones (audio, video, listas).\nEn Win10+ principalmente Abrir con.",
		L"파일 연결 추가(음성·동영상·재생목록).\nWin10+는 '연결 프로그램' 후보 등록이 주입니다.",
		L"添加文件关联（音频、视频、播放列表）。\nWin10+ 主要为“打开方式”候选。",
		L"إضافة ارتباطات (صوت/فيديو/قوائم).\nفي Win10+ غالباً مرشح فتح باستخدام.",
		L"Добавить ассоциации (аудио, видео, плейлисты).\nНа Win10+ в основном «Открыть с помощью».",
		L"Zuordnungen hinzufügen (Audio, Video, Playlists).\nUnter Win10+ vor allem Öffnen mit.",
		L"Adiciona associacoes (audio, video, playlists).\nNo Win10+ sobretudo Abrir com.",
		L"Koppelingen toevoegen (audio, video, playlists).\nOp Win10+ vooral Openen met.",
		L"Dodaje powiazania (audio, wideo, playlisty).\nNa Win10+ glownie Otworz za pomoca.",
		L"Iliskilendirme ekler (ses, video, listeler).\nWin10+'da genellikle Birlikte Ac."));
	m_tooltip.AddTool(GetDlgItem(IDC_CHECK_lrc), LL14(L"歌詞情報をネットから参照するようにします。\n数パターン試すため少し再生までに時間かかります。", L"Fetch lyrics from network.\nMay take longer to start playback.", L"Recuperer les paroles sur le reseau.\nPeut retarder le démarrage de la lecture.", L"Recupera testi dalla rete.\nPuo ritardare l'avvio della riproduzione.", L"Obtener letras de la red.\nPuede tardar mas en iniciar la reproducción.", L"가사 정보를 네트워크에서 조회.\n시도가 여러 번이라 재생 시작이 다소 지연될 수 있음.", L"从网络获取歌词。\n需尝试多种来源，播放可能稍慢。", L"جلب كلمات الأغاني من الشبكة.\nقد يتأخر بدء التشغيل.", L"Загружать текст песен из сети.\nСтарт воспроизведения может занять больше времени.", L"Texte aus dem Netz laden.\nWiedergabestart kann langer dauern.", L"Buscar letras na rede.\nPode demorar para iniciar reprodução.", L"Teksten ophalen via netwerk.\nAfspelen kan langer op starten.", L"Pobieraj teksty z sieci.\nStart odtwarzania moze trwac dluzej.", L"Sozleri agdan al.\nÇalma baslangici biraz gecikebilir."));
	m_tooltip.AddTool(GetDlgItem(IDC_SLIDER3), LL14(L"演奏のバッファ処理での割り込み時間を設定します。\n少なすぎると音飛びする可能性があります。", L"Set buffer interrupt time.\nToo low may cause audio glitches.", L"Regler le temps d'interruption du tampon.\nTrop bas peut provoquer des saccades audio.", L"Imposta tempo di interruzione buffer.\nTroppo basso puo causare salti audio.", L"Ajustar tiempo de interrupcion del buffer.\nMuy bajo puede causar cortes de audio.", L"버퍼 처리 인터럽트 시간 설정.\n너무 낮으면 끊김 가능.", L"设置播放缓冲中断时间。\n过低可能导致跳音。", L"ضبط وقت مقاطعة المخزن المؤقت.\nالمنخفض جداً قد يسبب تقطيعاً.", L"Задать время прерывания буфера.\nСлишком мало — возможны сбои звука.", L"Puffer-Unterbrechungszeit einstellen.\nZu niedrig kann Knackser verursachen.", L"Definir tempo de interrupcao do buffer.\nMuito baixo pode causar falhas de audio.", L"Buffer-onderbrekingstijd instellen.\nTe laag kan haperingen geven.", L"Ustaw czas przerwania bufora.\nZa niski moze powodowac przeskakiwanie.", L"Tampon kesme suresini ayarla.\nCok dusuk ses atlatabilir."));
	m_tooltip.AddTool(GetDlgItem(IDC_SLIDER5), LL14(L"描画の間隔時間を設定します。\nCPU使用が高いときに上げます。", L"Set render interval.\nIncrease when CPU usage is high.", L"Regler l'intervalle de rendu.\nAugmentez si le CPU est charge.", L"Imposta intervallo di rendering.\nAumenta se il CPU e sotto carico.", L"Ajustar intervalo de renderizado.\nSube si el CPU esta alto.", L"그리기 간격 설정.\nCPU 사용률이 높을 때 늘리세요.", L"设置绘制间隔。\nCPU 占用高时可增大。", L"ضبط فترة الرسم.\nزِدها عند ارتفاع استخدام المعالج.", L"Задать интервал отрисовки.\nУвеличьте при высокой нагрузке на CPU.", L"Render-Intervall einstellen.\nBei hoher CPU-Last erhohen.", L"Definir intervalo de renderizacao.\nAumente se a CPU estiver alta.", L"Renderinterval instellen.\nVerhoog bij hoge CPU-belasting.", L"Ustaw odstep renderowania.\nZwieksz przy wysokim obciazeniu CPU.", L"Cizim aralığıni ayarla.\nCPU yuksekken artir."));
	m_tooltip.AddTool(GetDlgItem(IDC_SLIDER_EQCODE), LL14(L"EQコード表示の更新間隔を設定します。\n短くすると追従が速く、長くすると負荷が下がります。", L"Set EQ chord display update interval.\nShorter = faster tracking; longer = lower load.", L"Intervalle de maj des accords EQ.\nPlus court = plus reactif; plus long = moins de charge.", L"Intervallo aggiornamento accordi EQ.\nPiu corto = piu reattivo; piu lungo = meno carico.", L"Intervalo de actualizacion de acordes EQ.\nMas corto = mas reactivo; mas largo = menos carga.", L"EQ 코드 표시 갱신 간격.\n짧을수록 빠른 추종, 길수록 부하 감소.", L"设置 EQ 和弦显示更新间隔。\n越短跟随越快，越长负载越低。", L"ضبط فاصل تحديث أكورد EQ.\nأقصر=تتبع أسرع؛ أطول=حمل أقل.", L"Интервал обновления аккордов EQ.\nКороче — быстрее; дольше — меньше нагрузка.", L"Update-Intervall der EQ-Akkorde.\nKuerzer = schneller; laenger = weniger Last.", L"Intervalo de atualizacao dos acordes EQ.\nMais curto = mais rapido; mais longo = menos carga.", L"Update-interval EQ-akkoorden.\nKorter = sneller; langer = minder belasting.", L"Interwal odswiezania akordow EQ.\nKrotszy = szybciej; dluzszy = mniejsze obciazenie.", L"EQ akor guncelleme aralığı.\nKisa = daha hizli; uzun = daha az yuk."));
	m_tooltip.AddTool(GetDlgItem(IDC_SLIDER6), LL14(L"スペアナの表示倍率を設定します。", L"Set spectrum display scale.", L"Regler l'echelle d'affichage du spectre.", L"Imposta scala visualizzazione spettro.", L"Ajustar escala de visualización del espectro.", L"스펙트럼 표시 배율 설정.", L"设置频谱显示倍率。", L"ضبط مقياس عرض الطيف.", L"Задать масштаб отображения спектра.", L"Spektrum-Anzeigeskala einstellen.", L"Definir escala de exibição do espectro.", L"Spectrumweergaveschaal instellen.", L"Ustaw skale wyświetlania spektrum.", L"Spektrum gösterim olcegini ayarla."));

	m_tooltip.AddTool(&m_updDontAsk, LL14(
		L"オンのままはい／いいえすると、次の起動ではこの確認を出さず、選んだほう（更新する／しない）を使います。外すと次の起動でまた尋ねます。",
		L"If on, later launches skip this prompt and use Yes (auto-update) or No (skip). Uncheck to ask again next launch.",
		L"Si coche, le prochain démarrage n'affiche plus cette demande et utilise Oui ou Non. Decochez pour redemander.",
		L"Se attivo, il prossimo avvio non chiede e usa Si o No. Togli per chiedere di nuovo.",
		L"Si esta marcado, el próximo inicio no pregunta y usa Si o No. Desmarque para volver a preguntar.",
		L"켜 두면 다음 실행에서 확인을 생략하고 예/아니요를 씁니다. 끄면 다음 실행에서 다시 묻습니다.",
		L"勾选后点是/否，下次启动不再询问。取消勾选则下次再问。",
		L"إذا كان محدداً يُتخطى السؤال في التشغيل التالي ويُستخدم نعم أو لا. ألغِ التحديد ليسأل مجدداً.",
		L"Если включено, при следующем запуске окно не показывается. Снимите, чтобы спросить снова.",
		L"Wenn an, fragt der naechste Start nicht und nutzt Ja oder Nein. Abhaken zum erneuten Fragen.",
		L"Se ligado, a proxima inicialização não pergunta e usa Sim ou Nao. Desmarque para perguntar de novo.",
		L"Aan: volgende start vraagt niet en gebruikt Ja of Nee. Uit om opnieuw te vragen.",
		L"Gdy włączone, nastepne uruchomienie nie pyta i uzywa Tak lub Nie. Odznacz, by pytac znow.",
		L"Aciksa sonraki acilista sorulmaz, Evet veya Hayir kullanilir. Kapatirsaniz tekrar sorulur."));
	m_tooltip.AddTool(&m_updAutoYes, LL14(
		L"自動更新「はい」。次回から尋ねないがオンなら、次の起動で新しい版があれば自動で入れます。演奏中の定期確認では入れません。",
		L"Auto-update Yes. If Don't ask is on, the next launch installs a newer build. Periodic checks never install while playing.",
		L"Oui = mise a jour auto au prochain démarrage si Ne plus demander est coche. Pas pendant la lecture.",
		L"Si = aggiorna da solo al prossimo avvio se Non chiedere e attivo. Non durante la riproduzione.",
		L"Si = actualiza solo en el próximo inicio si No preguntar esta marcado. No durante la reproducción.",
		L"자동 업데이트 예. 다음부터 묻지 않기가 켜져 있으면 다음 실행에서 새 버전이 있으면 자동 설치. 재생 중 정기 확인에서는 설치하지 않습니다.",
		L"自动更新“是”。若勾选下次不再询问，下次启动发现新版会自动安装。播放中的定期检查不会安装。",
		L"نعم للتحديث التلقائي عند التشغيل التالي إن كان عدم السؤال مفعّلاً. لا أثناء التشغيل.",
		L"Да — автообновление при следующем запуске, если «не спрашивать» включено. Во время воспроизведения не ставится.",
		L"Ja: beim naechsten Start automatisch, wenn Nicht mehr fragen an ist. Nicht während der Wiedergabe.",
		L"Sim: na proxima inicialização se Não perguntar estiver ligado. Não durante a reprodução.",
		L"Ja: bij de volgende start als Niet meer vragen aan staat. Niet tijdens afspelen.",
		L"Tak: przy następnym uruchomieniu, gdy Nie pytaj jest włączone. Nie podczas odtwarzania.",
		L"Evet: bir daha sorma aciksa sonraki acilista yeni surum varsa otomatik kurulur. Çalma sirasinda kurulmaz."));
	m_tooltip.AddTool(&m_updAutoNo, LL14(
		L"自動更新「いいえ」。次回から尋ねないがオンなら、次の起動でも更新しません。演奏中の定期確認でも入れません。",
		L"Auto-update No. If Don't ask is on, later launches skip updates. Periodic checks never install while playing.",
		L"Non = ignorer aussi au prochain démarrage si Ne plus demander est coche.",
		L"No = ignora anche al prossimo avvio se Non chiedere e attivo.",
		L"No = también omite en el próximo inicio si No preguntar esta marcado.",
		L"자동 업데이트 아니요. 다음부터 묻지 않기가 켜져 있으면 다음 실행에서도 건너뜁니다.",
		L"自动更新“否”。若勾选下次不再询问，下次启动也不更新。",
		L"لا: إن كان عدم السؤال مفعّلاً فلن يُحدَّث عند التشغيل التالي أيضاً.",
		L"Нет — следующие запуски тоже пропустят обновление, если «не спрашивать» включено.",
		L"Nein: beim naechsten Start ebenfalls nicht, wenn Nicht mehr fragen an ist.",
		L"Nao: a proxima inicialização também ignora se Não perguntar estiver ligado.",
		L"Nee: de volgende start slaat ook over als Niet meer vragen aan staat.",
		L"Nie: nastepne uruchomienie tez pominie, gdy Nie pytaj jest włączone.",
		L"Hayir: bir daha sorma aciksa sonraki acilista da guncellenmez."));
	m_tooltip.AddTool(&m_updCheckNow, LL14(
		L"今すぐ公式 ZIP を見に行きます。新しいものがあれば確認ダイアログを出します（次回から尋ねないのオン／オフは関係ありません）。",
		L"Check the official ZIP now. If a newer build exists, the Yes/No dialog appears regardless of Don't ask.",
		L"Verifier le ZIP officiel maintenant. S'il y a plus recent, la demande apparait meme si Ne plus demander est coche.",
		L"Controlla ora lo ZIP ufficiale. Se c'e una versione nuova, chiede anche se Non chiedere e attivo.",
		L"Comprobar ahora el ZIP oficial. Si hay uno mas nuevo, pregunta aunque No preguntar este marcado.",
		L"지금 공식 ZIP을 확인합니다. 새 버전이 있으면 다음부터 묻지 않기와 관계없이 확인 대화상자를 냅니다.",
		L"立即查看官方 ZIP。若有新版，无论是否勾选下次不再询问都会弹出确认。",
		L"تحقق الآن من أرشيف ZIP الرسمي. إن وُجد إصدار أحدث يظهر الحوار بغض النظر عن عدم السؤال.",
		L"Сейчас проверить официальный ZIP. Если есть новее — диалог появится независимо от «не спрашивать».",
		L"Jetzt offizielles ZIP pruefen. Ist eine neuere Version da, erscheint der Dialog unabhängig von Nicht mehr fragen.",
		L"Verificar agora o ZIP oficial. Se houver mais novo, o dialogo aparece mesmo com Não perguntar.",
		L"Nu het officiële ZIP controleren. Is er nieuwer, dan verschijnt de dialoog ongeacht Niet meer vragen.",
		L"Sprawdz teraz oficjalne ZIP. Jesli jest nowsze, okno zapyta niezaleznie od Nie pytaj.",
		L"Resmi ZIP'i simdi denetle. Daha yenisi varsa Bir daha sorma acik olsa da soru cikar."));
	CCustomControlUtility::FinalizeDialogToolTip(m_tooltip, 512, 10000);
	CCC_CaptionLayout(m_hWnd);
	LayoutHelpBtn();
	{
		HANDLE th = CreateThread(NULL, 0, RenderUpdatePeekProc, m_hWnd, 0, NULL);
		if (th)
			CloseHandle(th);
	}

	m_ms.SetMode(4);	m_hyouji2.SetMode(4);
	m_eqCode.SetMode(4);
	w_wups.SetMode(4);
	m_evr.SetCheck(savedata.evr);
	m_con.SetCheck(savedata.con);
	m_a.SetCheck(savedata.aero);
	COSVersion os;
	os.GetVersionString();
	if (os.in.dwMajorVersion < 6)
		m_a.ShowWindow(SW_HIDE);

	m_ffd.SetCheck(savedata.ffd);
	m_vob.SetCheck(savedata.vob);
	m_haali.SetCheck(savedata.haali);
	m_speana.SetCheck(savedata.speanamode);
	extern CPlayList* pl;
	extern COggDlg* og;
	extern int ip;
	ip = 0;
	og->KillTimer(4923);
	og->KillTimer(4924);
	if (pl) {
		pl->KillTimer(4923);
		pl->KillTimer(4924);
	}
	m_ms.SetRange(30, 80);
	if (savedata.ms < 30) savedata.ms = 30;
	m_ms.SetPos(savedata.ms);
	if (savedata.ms > 80) savedata.ms = 80;
	m_hyouji2.SetRange(1, 60);
	int ms2Pos = (savedata.ms2 + 15) / 16;
	if (ms2Pos < 1) ms2Pos = 1;
	if (ms2Pos > 60) ms2Pos = 60;
	m_hyouji2.SetPos(ms2Pos);
	m_eqCode.SetRange(16, 200);
	if (savedata.eqCodeMs < 16) savedata.eqCodeMs = 25;
	if (savedata.eqCodeMs > 200) savedata.eqCodeMs = 200;
	m_eqCode.SetPos(savedata.eqCodeMs);
	{
		const wchar_t* msUnit = LL14(L"ms", L"ms", L"ms", L"ms", L"ms", L"ms", L"毫秒", L"ms", L"мс", L"ms", L"ms", L"ms", L"ms", L"ms");
		CString s; s.Format(L"%d%s", savedata.ms, msUnit);
		m_ms2.SetWindowText(s);
		CString s2; s2.Format(L"%d%s", ms2Pos * 16, msUnit);
		m_hyouji3.SetWindowText(s2);
		CString s3; s3.Format(L"%d%s", savedata.eqCodeMs, msUnit);
		m_eqCodeMs.SetWindowText(s3);
	}
	SetTimer(11, 100, NULL);
	w_wups.SetRange(100, 1000);
	w_wups.SetPos((int)savedata.wup);

	//sl = &m_soundlist;
	slgc = 0;
	m_soundlist.Clear();
	DirectSoundEnumerate(DSEnumCallback, NULL);
	for (int k = 0; k < slgc; k++) {
		m_soundlist.AddString(sls[k]);
	}
	m_soundlist.SetCurSel(savedata.soundcur);

	// マイク(録音)端末: 共通列挙（savedata.mic_device）
	AudioMicDevFillCombo(m_miclist);
	AudioDevApplyRescanButton(&m_micRefresh);

	if (!pGraphBuilder)
		m_l.EnableWindow(FALSE);
	CString abc = savedata.zero;
	if (abc == L"") {
		m_ao.ShowWindow(FALSE);
	}
	// { 11025, 12000, 22050, 24000, 44100, 48000, 96000, 192000, 384000, 768000, 1536000, 3072000 };
	m_Hz.AddString(LL14(L"--低周波数帯- イコライザーでアップスケール対応し処理される", L"--Low freq- EQ upscale processed", L"--Basses fréq.- Traité par upscaling EQ", L"--Basse freq.- Elaborato con upscaling EQ", L"--Baja freq.- Procesado con upscaling EQ", L"--저주파 대역- 이퀄라이저 업스케일로 처리됨", L"--低频段- 均衡器升频处理后处理", L"--ترددات منخفضة- يُعالج بتكبير EQ", L"--Низкие част.- Обрабатывается с upscaling EQ", L"--Niedrige Freq.- Mit EQ-Upscaling verarbeitet", L"--Baixa freq.- Processado com upscaling EQ", L"--Lage freq.- Verwerkt met EQ-upscaling", L"--Niskie częst.- Przetwarzane z upscaling EQ", L"--Düşük frek.- EQ upscaling ile işlenir"),TRUE);
	m_Hz.AddString(L"11025");
	m_Hz.AddString(L"12000");
	m_Hz.AddString(L"22050");
	m_Hz.AddString(L"24000");
	m_Hz.AddString(LL14(L"--通常波数帯- イコライザー通常処理される", L"--Normal freq- EQ normal processed", L"--Fréq. normales- Traitement EQ normal", L"--Freq. normali- Elaborazione EQ normale", L"--Freq. normal- Procesado EQ normal", L"--일반 주파 대역- 이퀄라이저 일반 처리", L"--通常频段- 均衡器正常处理", L"--ترددات عادية- معالجة EQ عادية", L"--Обычные част.- Обычная обработка EQ", L"--Normale Freq.- Normale EQ-Verarbeitung", L"--Freq. normal- Processamento EQ normal", L"--Normale freq.- Normale EQ-verwerking", L"--Normalne częst.- Normalne przetwarzanie EQ", L"--Normal frek.- Normal EQ işleme"), TRUE);
	m_Hz.AddString(L"44100");
	m_Hz.AddString(L"48000");
	m_Hz.AddString(L"96000");
	m_Hz.AddString(L"192000");
	m_Hz.AddString(LL14(L"--高周波数帯- イコライザー処理されない場合がある", L"--High freq- EQ may not process", L"--Hautes fréq.- L'égaliseur peut ne pas traiter", L"--Alte freq.- L'EQ potrebbe non elaborare", L"--Alta freq.- El ecualizador puede no procesar", L"--고주파 대역- 이퀄라이저가 처리하지 않을 수 있음", L"--高频段- 均衡器可能无法处理", L"--ترددات عالية- قد لا يعالج المعادل", L"--Высокие част.- EQ может не обрабатывать", L"--Hohe Freq.- EQ verarbeitet ggf. nicht", L"--Alta freq.- O equalizador pode não processar", L"--Hoge freq.- EQ verwerkt mogelijk niet", L"--Wysokie częst.- EQ może nie przetwarzać", L"--Yüksek frek.- EQ işlemeyebilir"), TRUE);
	m_Hz.AddString(L"384000");
	m_Hz.AddString(L"768000");
	m_Hz.AddString(L"1536000");
	m_Hz.AddString(L"3072000 ");
	for (int l = 0; l < 12; l++) {
		if (savedata.samples == samp[l]) {
			m_Hz.SetCurSel(l);
			break;
		}
	}

	m_speana_num.AddString(LL14(L"音階", L"Scale", L"Gamme", L"Scala", L"Escala", L"음계", L"音阶", L"مقياس", L"Гамма", L"Tonleiter", L"Escala", L"Toonladder", L"Skala", L"Ölçek"));
	m_speana_num.AddString(LL14(L"低周波帯特化", L"Low freq focus", L"Focus basse fréquence", L"Focus basse frequenze", L"Enfoque bajas frecuencias", L"저주파 특화", L"低频特化", L"تركيز التردد المنخفض", L"Фокус низких частот", L"Tieffrequenz-Fokus", L"Foco baixas frequências", L"Laagfrequent focus", L"Fokus niskich częstotliwości", L"Düşük frekans odak"));
	m_speana_num.AddString(LL14(L"標準", L"Standard", L"Standard", L"Standard", L"Estándar", L"표준", L"标准", L"قياسي", L"Стандарт", L"Standard", L"Padrão", L"Standaard", L"Standard", L"Standart"));
	m_speana_num.AddString(LL14(L"高周波帯", L"High freq", L"Haute fréquence", L"Alta frequenza", L"Alta frecuencia", L"고주파대", L"高频带", L"التردد العالي", L"Высокие частоты", L"Hochfrequenz", L"Alta frequência", L"Hogefrequent", L"Wysokie częstotliwości", L"Yüksek frekans"));
	m_speana_num.AddString(LL14(L"音声特化", L"Voice focus", L"Focus vocal", L"Focus voce", L"Enfoque voz", L"음성 특화", L"人声特化", L"تركيز الصوت", L"Фокус голоса", L"Stimmen-Fokus", L"Foco vocal", L"Stemfocus", L"Fokus głosu", L"Ses odak"));
	m_speana_num.SetCurSel(savedata.speananum);


	m_netlrc.SetCheck(savedata.lrc_net);

	if (savedata.aero && !CCC_IsWin11()) {
		ReleaseRenderGrassBackdrop();
		renderbase = new CImageBase;
		renderbase->Create(NULL);
		renderbase->oya = this;
	}
	else {
		ReleaseRenderGrassBackdrop();
	}
	// テンプレート 0,0 は親クライアント原点（キャプション分だけ下）に出る。
	// 保存座標があればそこ、未設定(-1)ならオーナーのモニタ中央。
	ApplySavedPosition();
	// TOPMOST 禁止: 他UIがメインになったとき下に回せる。グラスはダイアログの直下へ。
	::SetWindowPos(m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	if (renderbase && renderbase->GetSafeHwnd())
		::SetWindowPos(renderbase->m_hWnd, m_hWnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

	EnableMainWindowLock(&savedata.renderMainLock, TRUE);
	CCC_MainLockSetHeaderRow(m_hWnd, 0, 18);
	CCC_MainLockBringToFront(m_hWnd);
	CCC_CaptionLayout(m_hWnd);
	LayoutHelpBtn();
	return TRUE;  // コントロールにフォーカスを設定しないとき、戻り値は TRUE となります
	              // 例外: OCX プロパティ ページの戻り値は FALSE となります
}

void CRender::LayoutHelpBtn()
{
	CCC_CaptionPlaceHelpBtn(m_hWnd, &m_help);
}

void CRender::ShowHelpSheet()
{
	if (g_rdHelpDlg && ::IsWindow(g_rdHelpDlg->GetSafeHwnd())) {
		CCC_PresentOwnedHelp(g_rdHelpDlg, this);
		return;
	}
	if (g_rdHelpDlg && !::IsWindow(g_rdHelpDlg->GetSafeHwnd()))
		g_rdHelpDlg = nullptr;
	// オーナー付きモードレス。ヘルプはオーナー上、他UI前面時は下へ（TOPMOSTしない）
	CRdHelpDlg* dlg = new CRdHelpDlg(this);
	if (!dlg->Create(IDD_RD_HELP, this)) {
		delete dlg;
		return;
	}
	g_rdHelpDlg = dlg;
	CCC_PresentOwnedHelp(dlg, this);
}

void CRender::OnBnClickedHelp()
{
	ShowHelpSheet();
}

void CRender::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogExBase::OnSize(nType, cx, cy);
	if (nType != SIZE_MINIMIZED) {
		CCC_CaptionLayout(m_hWnd);
		LayoutHelpBtn();
	}
}

void CRender::ApplySavedPosition()
{
	if (!GetSafeHwnd())
		return;
	CRect rc;
	GetWindowRect(&rc);
	int x = savedata.renderX;
	int y = savedata.renderY;
	if (x == -1 || y == -1) {
		RECT work = {};
		HWND hint = (m_pParent && ::IsWindow(m_pParent->GetSafeHwnd()))
			? m_pParent->GetSafeHwnd() : m_hWnd;
		HMONITOR mon = ::MonitorFromWindow(hint, MONITOR_DEFAULTTONEAREST);
		MONITORINFO mi = {};
		mi.cbSize = sizeof(mi);
		if (mon && ::GetMonitorInfo(mon, &mi))
			work = mi.rcWork;
		else if (!::SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0)) {
			m_acceptPos = 1;
			return;
		}
		x = work.left + ((work.right - work.left) - rc.Width()) / 2;
		y = work.top + ((work.bottom - work.top) - rc.Height()) / 2;
	}
	CCC_ClampWindowPos(x, y, rc.Width(), rc.Height());
	m_acceptPos = 1;
	SetWindowPos(NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	if (renderbase && renderbase->GetSafeHwnd()) {
		CRect placed;
		GetWindowRect(&placed);
		renderbase->MoveWindow(&placed);
	}
}

void CRender::RememberPos()
{
	if (!GetSafeHwnd() || ::IsIconic(m_hWnd))
		return;
	CRect rc;
	GetWindowRect(&rc);
	savedata.renderX = rc.left;
	savedata.renderY = rc.top;
	MpPersistSavedataQuick();
}

void CRender::OnExitSizeMove()
{
	CWnd::OnExitSizeMove();
	RememberPos();
}

void CRender::OnWindowPosChanged(WINDOWPOS* lpwndpos)
{
	CCustomBlurDialogExBase::OnWindowPosChanged(lpwndpos);
	if (!m_acceptPos)
		return;
	if (!lpwndpos || (lpwndpos->flags & (SWP_NOMOVE | SWP_HIDEWINDOW)))
		return;
	if (!GetSafeHwnd() || ::IsIconic(m_hWnd))
		return;
	savedata.renderX = lpwndpos->x;
	savedata.renderY = lpwndpos->y;
}

void CRender::OnDestroy()
{
	RememberPos();
	AudioMicDevUnregisterCombo(&m_miclist);
	if (g_rdHelpDlg && ::IsWindow(g_rdHelpDlg->GetSafeHwnd()))
		g_rdHelpDlg->DestroyWindow();
	CCustomBlurDialogExBase::OnDestroy();
}
BOOL CALLBACK CRender::DSEnumCallback(LPGUID pGUID, LPCWSTR strDesc,LPCWSTR strDrvName, LPVOID pContext)
{
	if (pGUID)
	{
		sls[slgc] = strDesc;
		CopyMemory(&slg[slgc], pGUID, sizeof(GUID));
		slgc++;
	}

	return TRUE;
}

void CRender::OnOK()
{
	OnBnClickedOk();
}

INT_PTR CRender::OnToolHitTest(CPoint point, TOOLINFO* pTI) const
{
	// TODO: ここに特定なコードを追加するか、もしくは基本クラスを呼び出してください。

	return CCustomBlurDialogExBase::OnToolHitTest(point, pTI);
}

BOOL CRender::PreTranslateMessage(MSG* pMsg)
{
	// TODO: ここに特定なコードを追加するか、もしくは基本クラスを呼び出してください。
		m_tooltip.RelayEvent(pMsg);

	return CCustomBlurDialogExBase::PreTranslateMessage(pMsg);
}

void CRender::OnBnClickedCancel2()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	CGraph *a = new CGraph(CWnd::FromHandle(GetSafeHwnd()));
	::SetWindowPos(m_hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	if (renderbase)::SetWindowPos(renderbase->m_hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	if(pGraphBuilder)
		a->DoModal();
	delete a;
}

void CRender::Onspc2x()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_spc2x.SetCheck(TRUE);
	m_spc4x.SetCheck(FALSE);
	m_spc8x.SetCheck(FALSE);
	m_spc16x.SetCheck(FALSE);
	m_spc1x.SetCheck(FALSE);
	savedata.spc=2;
}

void CRender::Onspc4x()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_spc2x.SetCheck(FALSE);
	m_spc4x.SetCheck(TRUE);
	m_spc8x.SetCheck(FALSE);
	m_spc16x.SetCheck(FALSE);
	m_spc1x.SetCheck(FALSE);
	savedata.spc=4;
}

void CRender::Onspc8x()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_spc2x.SetCheck(FALSE);
	m_spc4x.SetCheck(FALSE);
	m_spc8x.SetCheck(TRUE);
	m_spc16x.SetCheck(FALSE);
	m_spc1x.SetCheck(FALSE);
	savedata.spc=8;
}

void CRender::Onspc1x()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_spc2x.SetCheck(FALSE);
	m_spc4x.SetCheck(FALSE);
	m_spc8x.SetCheck(FALSE);
	m_spc16x.SetCheck(FALSE);
	m_spc1x.SetCheck(TRUE);
	savedata.spc=1;
}

void CRender::Onspc16x()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_spc2x.SetCheck(FALSE);
	m_spc4x.SetCheck(FALSE);
	m_spc8x.SetCheck(FALSE);
	m_spc16x.SetCheck(TRUE);
	m_spc1x.SetCheck(FALSE);
	savedata.spc=16;
}

void CRender::Onmp31()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_mp31.SetCheck(TRUE);
	m_mp315.SetCheck(FALSE);
	m_mp32.SetCheck(FALSE);
	m_mp325.SetCheck(FALSE);
	m_mp33.SetCheck(FALSE);
	savedata.mp3=1;
}

void CRender::Onmp315()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_mp31.SetCheck(FALSE);
	m_mp315.SetCheck(TRUE);
	m_mp32.SetCheck(FALSE);
	m_mp325.SetCheck(FALSE);
	m_mp33.SetCheck(FALSE);
	savedata.mp3=2;
}

void CRender::Onmp32()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_mp31.SetCheck(FALSE);
	m_mp315.SetCheck(FALSE);
	m_mp32.SetCheck(TRUE);
	m_mp325.SetCheck(FALSE);
	m_mp33.SetCheck(FALSE);
	savedata.mp3=3;
}

void CRender::Onmp325()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_mp31.SetCheck(FALSE);
	m_mp315.SetCheck(FALSE);
	m_mp32.SetCheck(FALSE);
	m_mp325.SetCheck(TRUE);
	m_mp33.SetCheck(FALSE);
	savedata.mp3=4;
}

void CRender::Onmp33()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_mp31.SetCheck(FALSE);
	m_mp315.SetCheck(FALSE);
	m_mp32.SetCheck(FALSE);
	m_mp325.SetCheck(FALSE);
	m_mp33.SetCheck(TRUE);
	savedata.mp3=5;
}

void CRender::Onkpi10()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_kpi10.SetCheck(TRUE);
	m_kpi15.SetCheck(FALSE);
	m_kpi20.SetCheck(FALSE);
	m_kpi25.SetCheck(FALSE);
	m_kpi30.SetCheck(FALSE);
	savedata.kpivol=1;
}

void CRender::Onkpi15()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_kpi10.SetCheck(FALSE);
	m_kpi15.SetCheck(TRUE);
	m_kpi20.SetCheck(FALSE);
	m_kpi25.SetCheck(FALSE);
	m_kpi30.SetCheck(FALSE);
	savedata.kpivol=2;
}

void CRender::Onkpi20()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_kpi10.SetCheck(FALSE);
	m_kpi15.SetCheck(FALSE);
	m_kpi20.SetCheck(TRUE);
	m_kpi25.SetCheck(FALSE);
	m_kpi30.SetCheck(FALSE);
	savedata.kpivol=3;
}

void CRender::Onkpi25()
{
	// TODO: ここにコントロール通知ハンドラ コードを追加します。
	m_kpi10.SetCheck(FALSE);
	m_kpi15.SetCheck(FALSE);
	m_kpi20.SetCheck(FALSE);
	m_kpi25.SetCheck(TRUE);
	m_kpi30.SetCheck(FALSE);
	savedata.kpivol=4;
}

void CRender::Onkpi30()
{
	m_kpi10.SetCheck(FALSE);
	m_kpi15.SetCheck(FALSE);
	m_kpi20.SetCheck(FALSE);
	m_kpi25.SetCheck(FALSE);
	m_kpi30.SetCheck(TRUE);
	savedata.kpivol=5;
}

void CRender::ApplyWinampVolChecks(int v)
{
	if (v < 1 || v > 5) v = 1;
	savedata.winampvol = v;
	m_wa1x.SetCheck(v == 1);
	m_wa2x.SetCheck(v == 2);
	m_wa3x.SetCheck(v == 3);
	m_wa4x.SetCheck(v == 4);
	m_wa5x.SetCheck(v == 5);
}

void CRender::Onwa1x() { ApplyWinampVolChecks(1); }
void CRender::Onwa2x() { ApplyWinampVolChecks(2); }
void CRender::Onwa3x() { ApplyWinampVolChecks(3); }
void CRender::Onwa4x() { ApplyWinampVolChecks(4); }
void CRender::Onwa5x() { ApplyWinampVolChecks(5); }

void CRender::ApplyCemuVolChecks(int v)
{
	if (v < 1 || v > 5) v = 1;
	savedata.cemuvol = v;
	m_ce1x.SetCheck(v == 1);
	m_ce2x.SetCheck(v == 2);
	m_ce3x.SetCheck(v == 3);
	m_ce4x.SetCheck(v == 4);
	m_ce5x.SetCheck(v == 5);
}

void CRender::Once1x() { ApplyCemuVolChecks(1); }
void CRender::Once2x() { ApplyCemuVolChecks(2); }
void CRender::Once3x() { ApplyCemuVolChecks(3); }
void CRender::Once4x() { ApplyCemuVolChecks(4); }
void CRender::Once5x() { ApplyCemuVolChecks(5); }

void CRender::OnCemuGimic()
{
	savedata.cemuGimic = (m_cemuGimic.GetCheck() == BST_CHECKED) ? 1 : 0;
	KpiV5SyncCrenderGimic(savedata.cemuGimic);
	OggKpiNotifyConfigChange();
}

void CRender::OnBnClicked24bit()
{
	savedata.bit24 = m_24.GetCheck();
	if (og) RenderRecreateSecondarySound(og);
}

void CRender::OnBnClicked32bit()
{
	savedata.bit32 = m_32bit.GetCheck();
	if (og) RenderRecreateSecondarySound(og);
}

void CRender::OnBnClickedCheck50()
{
	// TODO: ここにコントロール通知ハンドラー コードを追加します。
	savedata.m4a = m_m4a.GetCheck();
}



#include "Kpilist.h"
void CRender::Onkpi()
{
	/* タイマー経由のネスト DoModal は一覧が出ないことがある。ボタンから直接開く。 */
	CKpilist k(this);
	k.status = 0;
	k.DoModal();
	if (GetSafeHwnd())
		::SetWindowPos(m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	if (renderbase && renderbase->GetSafeHwnd())
		::SetWindowPos(renderbase->m_hWnd, m_hWnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void CRender::OnKpiPluginDl()
{
	OggKpiDownloadPlugins(this, TRUE, FALSE, TRUE);
}

void CRender::OnKpiPluginReload()
{
	OggKpiReloadPlugins(this);
}

/* Plugins.zip と同様: Last-Modified がローカルより新しいときだけ本体を取る。 */
static time_t RenderFileMtimeUtc(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	WIN32_FILE_ATTRIBUTE_DATA fad = {};
	if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad))
		return 0;
	ULARGE_INTEGER ull;
	ull.LowPart = fad.ftLastWriteTime.dwLowDateTime;
	ull.HighPart = fad.ftLastWriteTime.dwHighDateTime;
	if (ull.QuadPart < 116444736000000000ULL)
		return 0;
	return (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

static time_t RenderHttpLastModified(const wchar_t* url)
{
	if (!url || !url[0]) return 0;
	HINTERNET hInet = InternetOpenW(L"oggCEmuArcdata/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet) return 0;
	DWORD timeout = 8000;
	InternetSetOption(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));

	wchar_t noCache[512];
	_snwprintf_s(noCache, _TRUNCATE, L"%s?t=%llu", url, (unsigned long long)time(NULL));
	const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE
		| INTERNET_FLAG_PRAGMA_NOCACHE | INTERNET_FLAG_KEEP_CONNECTION
		| INTERNET_FLAG_NO_UI | INTERNET_FLAG_SECURE
		| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID | INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
	HINTERNET hUrl = InternetOpenUrlW(hInet, noCache, NULL, 0, flags, 0);
	if (!hUrl) {
		InternetCloseHandle(hInet);
		return 0;
	}
	DWORD status = 0, slen = sizeof(status);
	if (!HttpQueryInfo(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, NULL)
		|| status != 200) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		return 0;
	}
	time_t result = 0;
	char rawDate[256] = {};
	DWORD rawLen = sizeof(rawDate);
	if (HttpQueryInfoA(hUrl, HTTP_QUERY_LAST_MODIFIED, rawDate, &rawLen, NULL)) {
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
	InternetCloseHandle(hUrl);
	InternetCloseHandle(hInet);
	return result;
}

/* outSkipped=1: ローカルが最新（または判定不能で既存を維持）で本体 DL なし。 */
static BOOL RenderDownloadArcdataZip(CString& errOut, BOOL* outSkipped)
{
	errOut.Empty();
	if (outSkipped) *outSkipped = FALSE;
	wchar_t exePath[MAX_PATH] = {};
	if (!GetModuleFileNameW(NULL, exePath, MAX_PATH)) {
		errOut = LL14(L"実行ファイルの場所を取得できません。", L"Could not resolve exe path.",
			L"Impossible de trouver l'exe.", L"Impossibile risolvere percorso exe.",
			L"No se pudo resolver la ruta del exe.", L"실행 파일 경로를 확인할 수 없습니다.",
			L"无法解析程序路径。", L"تعذر تحديد مسار البرنامج.", L"Не удалось определить путь exe.",
			L"Exe-Pfad nicht ermittelbar.", L"Não foi possivel resolver o exe.",
			L"Exe-pad niet te bepalen.", L"Nie mozna ustalic sciezki exe.", L"Exe yolu cozulemedi.");
		return FALSE;
	}
	wchar_t* slash = wcsrchr(exePath, L'\\');
	if (slash) *(slash + 1) = 0;
	else exePath[0] = 0;

	wchar_t destZst[MAX_PATH] = {};
	_snwprintf_s(destZst, _TRUNCATE, L"%sarcdata.oxz", exePath);
	wchar_t dest7z[MAX_PATH] = {};
	_snwprintf_s(dest7z, _TRUNCATE, L"%sarcdata.7z", exePath);
	wchar_t destZip[MAX_PATH] = {};
	_snwprintf_s(destZip, _TRUNCATE, L"%sarcdata.zip", exePath);
	wchar_t tmpPath[MAX_PATH] = {};

	static const wchar_t* kUrlZst = L"https://ppp.oohara.jp/download/arcdata.oxz";
	static const wchar_t* kUrl7z = L"https://ppp.oohara.jp/download/arcdata.7z";
	static const wchar_t* kUrlZip = L"https://ppp.oohara.jp/download/arcdata.zip";
	const time_t remoteZst = RenderHttpLastModified(kUrlZst);
	const time_t remote7z = (remoteZst != 0) ? 0 : RenderHttpLastModified(kUrl7z);
	const wchar_t* kUrl = kUrlZip;
	wchar_t* destPath = destZip;
	time_t remote = 0;
	if (remoteZst != 0) {
		kUrl = kUrlZst;
		destPath = destZst;
		remote = remoteZst;
	} else if (remote7z != 0) {
		kUrl = kUrl7z;
		destPath = dest7z;
		remote = remote7z;
	} else {
		remote = RenderHttpLastModified(kUrlZip);
	}
	{
		const BOOL haveLocal =
			(GetFileAttributesW(destPath) != INVALID_FILE_ATTRIBUTES) ? TRUE : FALSE;
		if (haveLocal) {
			const time_t localMt = RenderFileMtimeUtc(destPath);
			if (remote == 0 || localMt == 0 || remote <= localMt + 120) {
				if (outSkipped) *outSkipped = TRUE;
				return TRUE;
			}
		}
	}
	_snwprintf_s(tmpPath, _TRUNCATE, L"%s.part", destPath);

	DeleteFileW(tmpPath);

	HINTERNET hInet = InternetOpenW(L"oggCEmuArcdata/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet) {
		errOut = LL14(L"ネットワークを初期化できません。", L"Could not init network.",
			L"Reseau indisponible.", L"Rete non disponibile.", L"Red no disponible.",
			L"네트워크 초기화 실패.", L"无法初始化网络。", L"تعذر تهيئة الشبكة.",
			L"Сеть недоступна.", L"Netzwerk nicht initialisierbar.",
			L"Não foi possivel iniciar a rede.", L"Netwerk starten mislukt.",
			L"Nie mozna zainicjowac sieci.", L"Ag başlatilamadi.");
		return FALSE;
	}
	DWORD timeout = 600000;
	InternetSetOption(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

	wchar_t noCache[512];
	_snwprintf_s(noCache, _TRUNCATE, L"%s?t=%llu", kUrl, (unsigned long long)time(NULL));
	const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE
		| INTERNET_FLAG_PRAGMA_NOCACHE | INTERNET_FLAG_KEEP_CONNECTION
		| INTERNET_FLAG_NO_UI | INTERNET_FLAG_SECURE
		| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID | INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
	HINTERNET hUrl = InternetOpenUrlW(hInet, noCache, NULL, 0, flags, 0);
	if (!hUrl) {
		InternetCloseHandle(hInet);
		errOut = LL14(L"ダウンロードに失敗しました。", L"Download failed.",
			L"Échec du telechargement.", L"Download non riuscito.", L"Fallo la descarga.",
			L"다운로드 실패.", L"下载失败。", L"فشل التنزيل.", L"Сбой загрузки.",
			L"Download fehlgeschlagen.", L"Falha no download.", L"Download mislukt.",
			L"Pobieranie nieudane.", L"Indirme başarısız.");
		return FALSE;
	}

	DWORD status = 0, slen = sizeof(status);
	if (!HttpQueryInfo(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, NULL)
		|| status < 200 || status >= 300) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		errOut = LL14(L"ダウンロードに失敗しました（サーバー応答エラー）。",
			L"Download failed (server error).", L"Échec du telechargement (serveur).",
			L"Download non riuscito (server).", L"Fallo la descarga (servidor).",
			L"다운로드 실패(서버 오류).", L"下载失败（服务器错误）。", L"فشل التنزيل (خطأ بالخادم).",
			L"Сбой загрузки (ошибка сервера).", L"Download fehlgeschlagen (Server).",
			L"Falha no download (servidor).", L"Download mislukt (server).",
			L"Pobieranie nieudane (serwer).", L"Indirme başarısız (sunucu).");
		return FALSE;
	}

	HANDLE hFile = CreateFileW(tmpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		errOut = LL14(L"一時ファイルを作成できません。", L"Could not create temp file.",
			L"Fichier temporaire impossible.", L"Impossibile creare file temporaneo.",
			L"No se pudo crear archivo temporal.", L"임시 파일을 만들 수 없습니다.",
			L"无法创建临时文件。", L"تعذر إنشاء ملف مؤقت.", L"Не удалось создать временный файл.",
			L"Temp-Datei nicht erstellbar.", L"Não foi possivel criar arquivo temporario.",
			L"Tijdelijk bestand maken mislukt.", L"Nie mozna utworzyc pliku tymczasowego.",
			L"Gecici dosya olusturulamadi.");
		return FALSE;
	}

	char buf[16384];
	DWORD nread = 0;
	ULONGLONG total = 0;
	BOOL ok = TRUE;
	while (InternetReadFile(hUrl, buf, sizeof(buf), &nread) && nread > 0) {
		DWORD written = 0;
		if (!WriteFile(hFile, buf, nread, &written, NULL) || written != nread) {
			ok = FALSE;
			break;
		}
		total += written;
	}
	CloseHandle(hFile);
	InternetCloseHandle(hUrl);
	InternetCloseHandle(hInet);

	if (!ok || total < 64) {
		DeleteFileW(tmpPath);
		errOut = LL14(L"ダウンロードに失敗しました（ファイルが不正です）。",
			L"Download failed (invalid file).", L"Échec du telechargement (fichier invalide).",
			L"Download non riuscito (file non valido).", L"Fallo la descarga (archivo invalido).",
			L"다운로드 실패(잘못된 파일).", L"下载失败（文件无效）。", L"فشل التنزيل (ملف غير صالح).",
			L"Сбой загрузки (некорректный файл).", L"Download fehlgeschlagen (ungueltige Datei).",
			L"Falha no download (arquivo invalido).", L"Download mislukt (ongeldig bestand).",
			L"Pobieranie nieudane (nieprawidlowy plik).", L"Indirme başarısız (gecersiz dosya).");
		return FALSE;
	}

	DeleteFileW(destPath);
	if (!MoveFileW(tmpPath, destPath)) {
		if (!CopyFileW(tmpPath, destPath, FALSE)) {
			DeleteFileW(tmpPath);
			errOut = LL14(L"arcdata.oxz / 7z / zip を保存できません。", L"Could not save arcdata.oxz/7z/zip.",
				L"Impossible d'enregistrer arcdata.", L"Impossibile salvare arcdata.",
				L"No se pudo guardar arcdata.", L"arcdata 를 저장할 수 없습니다.",
				L"无法保存 arcdata。", L"تعذر حفظ arcdata.", L"Не удалось сохранить arcdata.",
				L"arcdata konnte nicht gespeichert werden.", L"Não foi possivel gravar arcdata.",
				L"arcdata opslaan mislukt.", L"Nie mozna zapisac arcdata.",
				L"arcdata kaydedilemedi.");
			return FALSE;
		}
		DeleteFileW(tmpPath);
	}
	if (destPath != destZst) DeleteFileW(destZst);
	if (destPath != dest7z) DeleteFileW(dest7z);
	if (destPath != destZip) DeleteFileW(destZip);
	return TRUE;
}

void CRender::OnEmuArcdataDl()
{
	const int ans = AfxMessageBox(LL14(
		L"hoot 互換の arcdata.oxz / 7z / zip を確認します。\noxz があれば優先し、なければ 7z、さらになければ zip を取得します。\nサーバ側が新しいときだけダウンロードし、実行ファイルと同じ場所に保存します。\nよろしいですか？",
		L"Check hoot-compatible arcdata.oxz / 7z / zip.\nPrefer oxz, then 7z, then zip. Download only if the server copy is newer,\nand save it next to the executable.\nContinue?",
		L"Verifier arcdata.zip (hoot).\nTélécharger seulement si plus recent.\nContinuer ?",
		L"Controllare arcdata.zip (hoot).\nScaricare solo se piu recente.\nContinuare?",
		L"Comprobar arcdata.zip (hoot).\nDescargar solo si es mas reciente.\nContinuar?",
		L"hoot 호환 arcdata.zip 확인.\n서버가 더 새것일 때만 받아\n실행 파일 옆에 저장합니다.\n계속할까요?",
		L"检查 hoot 兼容的 arcdata.zip。\n仅当服务器更新时下载并保存到程序同目录。\n继续？",
		L"التحقق من arcdata.zip.\nالتنزيل فقط إذا كان أحدث. متابعة؟",
		L"Проверить arcdata.zip.\nСкачать только если новее. Продолжить?",
		L"arcdata.zip pruefen.\nNur bei neuerer Serverversion laden. Fortfahren?",
		L"Verificar arcdata.zip.\nBaixar so se mais recente. Continuar?",
		L"arcdata.zip controleren.\nAlleen downloaden als nieuwer. Doorgaan?",
		L"Sprawdzic arcdata.zip.\nPobrac tylko gdy nowszy. Kontynuowac?",
		L"arcdata.zip kontrol.\nSadece daha yeniyse indir. Devam?"),
		MB_YESNO | MB_ICONQUESTION);
	if (ans != IDYES)
		return;

	CWaitCursor wait;
	if (m_emuArcdataDl.GetSafeHwnd())
		m_emuArcdataDl.EnableWindow(FALSE);
	CString err;
	BOOL skipped = FALSE;
	const BOOL ok = RenderDownloadArcdataZip(err, &skipped);
	if (m_emuArcdataDl.GetSafeHwnd())
		m_emuArcdataDl.EnableWindow(TRUE);

	if (!ok) {
		if (err.IsEmpty())
			err = LL14(L"arcdata.oxz / 7z / zip の取得に失敗しました。", L"Failed to obtain arcdata.oxz/7z/zip.",
				L"Échec de l'obtention d'arcdata.zip.", L"Acquisizione arcdata.zip non riuscita.",
				L"Fallo al obtener arcdata.zip.", L"arcdata.zip 확보 실패.", L"获取 arcdata.zip 失败。",
				L"فشل الحصول على arcdata.zip.", L"Не удалось получить arcdata.zip.",
				L"arcdata.zip konnte nicht geholt werden.", L"Falha ao obter arcdata.zip.",
				L"arcdata.zip ophalen mislukt.", L"Nie udalo sie pobrac arcdata.zip.",
				L"arcdata.zip alinamadi.");
		AfxMessageBox(err, MB_ICONERROR);
		return;
	}

	if (skipped) {
		AfxMessageBox(LL14(
			L"arcdata.oxz / 7z / zip は最新です。\nダウンロードは行いませんでした。",
			L"arcdata.oxz/7z/zip is already up to date.\nNo download was performed.",
			L"arcdata.zip est deja a jour.\nAucun telechargement.",
			L"arcdata.zip e gia aggiornato.\nNessun download.",
			L"arcdata.zip ya esta actualizado.\nNo se descargo.",
			L"arcdata.zip 는 최신입니다.\n다운로드하지 않았습니다.",
			L"arcdata.zip 已是最新。\n未下载。",
			L"arcdata.zip محدّث بالفعل.\nلم يتم التنزيل.",
			L"arcdata.zip уже актуален.\nЗагрузка не выполнялась.",
			L"arcdata.zip ist aktuell.\nKein Download.",
			L"arcdata.zip ja esta atualizado.\nNenhum download.",
			L"arcdata.zip is al actueel.\nGeen download.",
			L"arcdata.zip jest aktualny.\nNie pobrano.",
			L"arcdata.zip guncel.\nIndirme yapilmadi."),
			MB_ICONINFORMATION);
		return;
	}

	/* 配置完了を先に通知（保存先は常に exe 隣） */
	AfxMessageBox(LL14(
		L"完了しました。\narcdata.oxz、7z、または zip を実行ファイルと同じ場所に保存しました。",
		L"Done.\narcdata.oxz, 7z, or zip was saved next to the executable.",
		L"Termine.\narcdata.zip enregistre à côté de l'exe.",
		L"Completato.\narcdata.zip salvato accanto all'exe.",
		L"Completado.\narcdata.zip guardado junto al exe.",
		L"완료했습니다.\narcdata.zip 를 실행 파일과 같은 위치에 저장했습니다.",
		L"完成。\narcdata.zip 已保存到程序同目录。",
		L"اكتمل.\nتم حفظ arcdata.zip بجانب البرنامج.",
		L"Готово.\narcdata.zip сохранён рядом с exe.",
		L"Fertig.\narcdata.zip neben der Exe gespeichert.",
		L"Concluido.\narcdata.zip gravado ao lado do exe.",
		L"Klaar.\narcdata.zip naast de exe opgeslagen.",
		L"Gotowe.\nZapisano arcdata.zip obok exe.",
		L"Tamam.\narcdata.zip exe yanina kaydedildi."),
		MB_ICONINFORMATION);

	{
		wchar_t root[MAX_PATH];
		CEmuMgrGetEffectiveDataRoot(NULL, root, MAX_PATH);
		CEmuCatalogInvalidateCache();
		CEmuMgrReload(CEmuMgrGet(), root);
	}
}

extern HFONT	hFont;
#include "afxdlgs.h"

// チェックは midPlayPrefer。リスト表示は即 Refresh。CEmu MIDI 再生中は zip を閉じて開き直す。
void CRender::ApplyMidPreferUi()
{
	if (m_midPreferKpi.GetSafeHwnd())
		m_midPreferKpi.SetCheck(savedata.midPlayPrefer == 0 ? BST_CHECKED : BST_UNCHECKED);
	if (m_midPreferVst.GetSafeHwnd())
		m_midPreferVst.SetCheck(savedata.midPlayPrefer == 1 ? BST_CHECKED : BST_UNCHECKED);
	if (m_midPreferHost.GetSafeHwnd())
		m_midPreferHost.SetCheck(savedata.midPlayPrefer == 2 ? BST_CHECKED : BST_UNCHECKED);
	if (m_vstHostPreset.GetSafeHwnd())
		m_vstHostPreset.EnableWindow(savedata.midPlayPrefer == 2);
}

void CRender::FillVstHostPresetCombo()
{
	if (!m_vstHostPreset.GetSafeHwnd()) return;
	m_vstHostPreset.ResetContent();
	const int n = VstHostPresetCount();
	if (n <= 0) {
		m_vstHostPreset.AddString(LL14(L"(なし)", L"(none)", L"(aucun)", L"(nessuno)", L"(ninguno)",
			L"(없음)", L"(无)", L"(لا شيء)", L"(нет)", L"(keine)",
			L"(nenhum)", L"(geen)", L"(brak)", L"(yok)"));
		m_vstHostPreset.SetCurSel(0);
		return;
	}
	for (int i = 0; i < n; ++i) {
		wchar_t name[64] = {};
		if (!VstHostPresetName(i, name, 64) || !name[0])
			_snwprintf_s(name, _TRUNCATE, L"%d", i + 1);
		m_vstHostPreset.AddString(name);
	}
	int sel = savedata.vstHostPlayPreset;
	if (sel < 0 || sel >= n) sel = 0;
	m_vstHostPreset.SetCurSel(sel);
}

static void RenderNotifyMidiPrefer()
{
	KpiV5SyncKbsasamiOptions(savedata.midPlayPrefer);
	extern CPlayList* pl;
	if (pl) pl->RefreshMidiPlayModes();
	extern void CEmuRequestMidiEngineReplay();
	CEmuRequestMidiEngineReplay();
}

void CRender::OnMidPreferKpi()
{
	savedata.midPlayPrefer = 0;
	ApplyMidPreferUi();
	RenderNotifyMidiPrefer();
}

void CRender::OnMidPreferVst()
{
	savedata.midPlayPrefer = 1;
	ApplyMidPreferUi();
	RenderNotifyMidiPrefer();
}

void CRender::OnMidPreferHost()
{
	savedata.midPlayPrefer = 2;
	ApplyMidPreferUi();
	RenderNotifyMidiPrefer();
}

void CRender::OnVstHostPresetChange()
{
	const int i = m_vstHostPreset.GetCurSel();
	if (i >= 0 && i < 100)
		savedata.vstHostPlayPreset = i;
}

void CRender::LayoutMidiVstRows()
{
	if (!m_vstMultiCombo.GetSafeHwnd() || !m_vstScanNow.GetSafeHwnd())
		return;
	CRect combo, scan;
	m_vstMultiCombo.GetWindowRect(&combo);
	ScreenToClient(&combo);
	m_vstScanNow.GetWindowRect(&scan);
	ScreenToClient(&scan);
	const int fieldL = combo.left;
	const int fieldW = combo.Width();
	const int btnL = scan.left;
	const int btnW = scan.Width();
	if (fieldW < 8 || btnW < 8)
		return;

	int comboH = combo.Height();
	int btnH = scan.Height();
	if (comboH > btnH * 3)
		comboH = btnH;
	m_vstScanNow.SetWindowPos(NULL, btnL, combo.top, btnW, comboH,
		SWP_NOZORDER | SWP_NOACTIVATE);

	CWnd* fields[4] = { &m_vstMultiDll, &m_vstGsSf2, &m_vstExtraPath, &m_vstXgSf2 };
	CWnd* btns[4] = { &m_vstMultiBrowse, &m_vstGsSf2Browse, &m_vstExtraBrowse, &m_vstXgSf2Browse };
	for (int i = 0; i < 4; ++i) {
		if (!fields[i]->GetSafeHwnd() || !btns[i]->GetSafeHwnd())
			continue;
		CRect fr;
		fields[i]->GetWindowRect(&fr);
		ScreenToClient(&fr);
		fields[i]->SetWindowPos(NULL, fieldL, fr.top, fieldW, fr.Height(),
			SWP_NOZORDER | SWP_NOACTIVATE);
		btns[i]->SetWindowPos(NULL, btnL, fr.top, btnW, fr.Height(),
			SWP_NOZORDER | SWP_NOACTIVATE);
	}
}

void CRender::FillVstMultiCombo()
{
	m_vstMultiCombo.ResetContent();
	int mapperIdx = m_vstMultiCombo.AddString(LL14(
		L"Windows MIDIマッパー", L"Windows MIDI Mapper", L"Mappeur MIDI Windows",
		L"Mapper MIDI Windows", L"Asignador MIDI de Windows", L"Windows MIDI 매퍼",
		L"Windows MIDI 映射器", L"مخطط MIDI في Windows", L"MIDI-маппер Windows",
		L"Windows-MIDI-Mapper", L"Mapeador MIDI do Windows", L"Windows MIDI-mapper",
		L"Mapowanie MIDI Windows", L"Windows MIDI eşleyici"));
	m_vstMultiCombo.SetItemData(mapperIdx, (DWORD_PTR)MIDI_MAPPER);
	int sel = 0;
	const UINT n = midiOutGetNumDevs();
	for (UINT i = 0; i < n; ++i) {
		MIDIOUTCAPS c = {};
		if (midiOutGetDevCaps(i, &c, sizeof(c)) != MMSYSERR_NOERROR) continue;
		if (!c.szPname[0]) continue;
		int idx = m_vstMultiCombo.AddString(c.szPname);
		m_vstMultiCombo.SetItemData(idx, (DWORD_PTR)i);
		if (savedata.midiOutName[0] && _tcsicmp(savedata.midiOutName, c.szPname) == 0)
			sel = idx;
	}
	m_vstMultiCombo.SetCurSel(sel);
}

void CRender::OnVstExtraBrowse()
{
	CFileDialog dlg(TRUE, L"dll", NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		L"VST / SoundFont (*.dll;*.vst3;*.sf2)|*.dll;*.vst3;*.sf2|SoundFont (*.sf2)|*.sf2|All (*.*)|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	m_vstExtraPath.SetWindowText(dlg.GetPathName());
	SuggestCompanionSf2(m_vstExtraPath, m_vstXgSf2);
	EnableGsXgSf2Fields();
}

void CRender::OnVstMultiBrowse()
{
	CFileDialog dlg(TRUE, L"dll", NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		L"VST / SoundFont (*.dll;*.vst3;*.sf2)|*.dll;*.vst3;*.sf2|SoundFont (*.sf2)|*.sf2|All (*.*)|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	m_vstMultiDll.SetWindowText(dlg.GetPathName());
	SuggestCompanionSf2(m_vstMultiDll, m_vstGsSf2);
	EnableGsXgSf2Fields();
}

void CRender::OnVstGsSf2Browse()
{
	CFileDialog dlg(TRUE, L"sf2", NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		L"SoundFont (*.sf2)|*.sf2|All (*.*)|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	m_vstGsSf2.SetWindowText(dlg.GetPathName());
}

void CRender::OnVstXgSf2Browse()
{
	CFileDialog dlg(TRUE, L"sf2", NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		L"SoundFont (*.sf2)|*.sf2|All (*.*)|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	m_vstXgSf2.SetWindowText(dlg.GetPathName());
}

void CRender::OnVstGsPathChange()
{
	SuggestCompanionSf2(m_vstMultiDll, m_vstGsSf2);
	EnableGsXgSf2Fields();
}

void CRender::OnVstXgPathChange()
{
	SuggestCompanionSf2(m_vstExtraPath, m_vstXgSf2);
	EnableGsXgSf2Fields();
}

void CRender::SuggestCompanionSf2(CCustomEdit& plugin, CCustomEdit& sf2)
{
	if (!plugin.GetSafeHwnd() || !sf2.GetSafeHwnd()) return;
	CString plug, cur;
	plugin.GetWindowText(plug);
	sf2.GetWindowText(cur);
	if (cur.GetLength() > 0) return;
	if (!VstPluginUsesSoundFontFile(plug)) return;
	wchar_t found[VST_PATH_CHARS] = {};
	if (!VstFindCompanionSoundFont(plug, found, VST_PATH_CHARS) || !found[0])
		return;
	sf2.SetWindowText(found);
}

void CRender::EnableGsXgSf2Fields()
{
	if (!m_vstGsSf2.GetSafeHwnd() || !m_vstXgSf2.GetSafeHwnd()) return;
	CString gs, xg;
	m_vstMultiDll.GetWindowText(gs);
	m_vstExtraPath.GetWindowText(xg);
	const BOOL gsOn = VstPluginUsesSoundFontFile(gs) ? TRUE : FALSE;
	const BOOL xgOn = VstPluginUsesSoundFontFile(xg) ? TRUE : FALSE;
	m_vstGsSf2.SetReadOnly(!gsOn);
	m_vstXgSf2.SetReadOnly(!xgOn);
	if (m_vstGsSf2Browse.GetSafeHwnd())
		m_vstGsSf2Browse.EnableWindow(gsOn);
	if (m_vstXgSf2Browse.GetSafeHwnd())
		m_vstXgSf2Browse.EnableWindow(xgOn);
	CWnd* gsLab = GetDlgItem(IDC_STATIC_VST_GS_SF2);
	CWnd* xgLab = GetDlgItem(IDC_STATIC_VST_XG_SF2);
	if (gsLab) gsLab->EnableWindow(gsOn);
	if (xgLab) xgLab->EnableWindow(xgOn);
}

void CRender::OnVstScanNow()
{
	FillVstMultiCombo();
}


void CRender::OnFontMain()
{
	LOGFONT dlgLogFont;
	memset(&dlgLogFont, 0, sizeof(LOGFONT));
	
	if (_tcslen(savedata.font1) > 0 && DeserializeLogFont(savedata.font1, &dlgLogFont)) {
		// Loaded saved font attributes successfully
	} else {
		LOGFONT      logFont;
		CFont* f = CFont::FromHandle(hFont);
		if (f) {
			f->GetLogFont(&logFont);
		} else {
			memset(&logFont, 0, sizeof(LOGFONT));
			_tcscpy(logFont.lfFaceName, _T("ＭＳ ゴシック"));
		}
		dlgLogFont = logFont;
		dlgLogFont.lfHeight = -16; // Standard size for editing
		dlgLogFont.lfWidth = 0;
		if (_tcslen(savedata.font1) > 0) {
			_tcscpy(dlgLogFont.lfFaceName, savedata.font1);
		}
	}

	CFontDialog fontDlg(&dlgLogFont);
	if (fontDlg.DoModal() == IDOK){
		SerializeLogFont(fontDlg.m_cf.lpLogFont, savedata.font1, 1024);
		
		DeleteObject(hFont);
		LOGFONT logFont = *(fontDlg.m_cf.lpLogFont);
		logFont.lfHeight *= 4;
		logFont.lfWidth *= 4;
		hFont = CreateFontIndirect(&logFont);
		
		if (og) {
			og->Invalidate();
			og->RedrawWindow();
		}
	}
}

#include "PlayList.h"
extern CPlayList *pl;
void CRender::OnFontList()
{
	if (!pl) return;
	LOGFONT dlgLogFont;
	memset(&dlgLogFont, 0, sizeof(LOGFONT));

	if (_tcslen(savedata.font2) > 0 && DeserializeLogFont(savedata.font2, &dlgLogFont)) {
		// Loaded saved list font successfully
	} else {
		LOGFONT      logFont;
		CFont* f = pl->m_lc.GetFont();
		if (f) {
			f->GetLogFont(&logFont);
		} else {
			memset(&logFont, 0, sizeof(LOGFONT));
			_tcscpy(logFont.lfFaceName, _T("メイリオ"));
			logFont.lfHeight = -15;
			logFont.lfCharSet = SHIFTJIS_CHARSET;
		}
		dlgLogFont = logFont;
		if (_tcslen(savedata.font2) > 0) {
			_tcscpy(dlgLogFont.lfFaceName, savedata.font2);
		}
	}

	CFontDialog fontDlg(&dlgLogFont, CF_SCREENFONTS);
	if (fontDlg.DoModal() == IDOK){
		if (pl->m_fontList.GetSafeHandle()) {
			pl->m_fontList.DeleteObject();
		}
		if (pl->m_fontList.CreateFontIndirect(fontDlg.m_cf.lpLogFont)) {
			pl->m_lc.SetFont(&pl->m_fontList, TRUE);
			pl->m_find.SetFont(&pl->m_fontList, TRUE);
			SerializeLogFont(fontDlg.m_cf.lpLogFont, savedata.font2, 1024);
			pl->m_lc.Invalidate();
			pl->m_find.Invalidate();
		}
	}
}


void CRender::OnBnClickedOk()
{
	// TODO: ここにコントロール通知ハンドラー コードを追加します。
	savedata.render = m_1.GetCurSel();
	savedata.evr = m_evr.GetCheck();
	savedata.con = m_con.GetCheck();
	savedata.aero = m_a.GetCheck();
	savedata.ffd = m_ffd.GetCheck();
	savedata.vob = m_vob.GetCheck();
	savedata.haali = m_haali.GetCheck();
	savedata.audiost = m_audiost.GetCheck();
	savedata.bit24 = m_24.GetCheck();
	savedata.bit32 = m_32bit.GetCheck();
	savedata.m4a = m_m4a.GetCheck();
	savedata.lrc_net = m_netlrc.GetCheck();
	savedata.ms = m_ms.GetPos();
	savedata.ms2 = m_hyouji2.GetPos() * 16;
	savedata.eqCodeMs = m_eqCode.GetPos();
	if (savedata.eqCodeMs < 16) savedata.eqCodeMs = 16;
	if (savedata.eqCodeMs > 500) savedata.eqCodeMs = 500;
	savedata.speanamode = m_speana.GetCheck();
	savedata.speananum = m_speana_num.GetCurSel();
	savedata.lang = m_comboLang.GetCurSel();
	if (savedata.lang >= 0 && savedata.lang <= 13) {
		wchar_t lb[8];
		_itow_s(savedata.lang, lb, 10);
		SetEnvironmentVariableW(L"OGG_UI_LANG", lb);
	}
	int ihz = m_Hz.GetCurSel();
	if (ihz >= 0 && ihz < 12)
		savedata.samples = samp[ihz];
	savedata.upscale_enable = m_upscale.GetCheck() ? 1 : 0;
	{
		int sv = m_surround.GetPos();
		if (sv < 0) sv = 0;
		if (sv > 100) sv = 100;
		savedata.surround = sv;
	}
	int sp = m_speaker.GetCurSel();
	savedata.speaker_layout = (sp >= 0 && sp <= 5) ? sp : 0;
	int dev = m_soundlist.GetCurSel();
	if (dev >= 0) {
		memcpy(&savedata.soundguid, &slg[dev], sizeof(GUID));
		if (dev == 0)
			savedata.soundguid = { 0,0,0,0 };
		savedata.soundcur = dev;
	}
	AudioMicDevApplyFromCombo(m_miclist);
	{
		CString extra, dll, gsSf, xgSf;
		m_vstExtraPath.GetWindowText(extra);
		m_vstMultiDll.GetWindowText(dll);
		m_vstGsSf2.GetWindowText(gsSf);
		m_vstXgSf2.GetWindowText(xgSf);
		_tcsncpy_s(savedata.vstExtraPath, extra, _TRUNCATE);
		_tcsncpy_s(savedata.vstMultiDll, dll, _TRUNCATE);
		_tcsncpy_s(savedata.vstGsSoundFont, gsSf, _TRUNCATE);
		_tcsncpy_s(savedata.vstXgSoundFont, xgSf, _TRUNCATE);
		/* CEmu は zip ドロップ＋ exe\\data 固定。旧カスタムパスは破棄 */
		savedata.cemuDataPath[0] = 0;
		{
			extern int CEmuMidiLiveActive(void);
			extern int OggPlaybackBusy();
			/* 再生中に catalog を組み替えると live.ge / zip がダングリングして落ちる */
			if (!CEmuMidiLiveActive() && !OggPlaybackBusy()) {
				wchar_t root[MAX_PATH];
				CEmuMgrGetEffectiveDataRoot(NULL, root, MAX_PATH);
				CEmuMgrReload(CEmuMgrGet(), root);
			}
		}
		savedata.vstMultiName[0] = 0;
		savedata.midiOutName[0] = 0;
		int i = m_vstMultiCombo.GetCurSel();
		if (i > 0) {
			CString name;
			m_vstMultiCombo.GetLBText(i, name);
			_tcsncpy_s(savedata.midiOutName, name, _TRUNCATE);
		}
		{
			int hp = m_vstHostPreset.GetCurSel();
			if (hp >= 0 && hp < 100)
				savedata.vstHostPlayPreset = hp;
		}
		if (dll.GetLength() > 0) {
			const TCHAR* leaf = dll;
			const TCHAR* slash = _tcsrchr(dll, _T('\\'));
			if (slash) leaf = slash + 1;
			_tcsncpy_s(savedata.vstMultiName, leaf, _TRUNCATE);
		}
	}
	extern int gameon;
	ReleaseRenderGrassBackdrop();
	if (m_modeless) {
		MpPersistSavedataQuick();
		CloseModeless();
	} else {
		CCustomBlurDialogExBase::OnOK();
	}
}

void CRender::OnCbnSelchangeMic()
{
	AudioMicDevApplyFromCombo(m_miclist);
}

void CRender::OnMicDevRefresh()
{
	AudioDevRebuildAll();
}



static BOOL RenderRegReadDefaultString(HKEY hKey, CString& out)
{
	out.Empty();
	DWORD type = 0;
	DWORD cb = 0;
	LONG r = RegQueryValueEx(hKey, NULL, NULL, &type, NULL, &cb);
	if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || cb < sizeof(TCHAR))
		return FALSE;
	LPTSTR buf = out.GetBuffer((int)(cb / sizeof(TCHAR) + 1));
	r = RegQueryValueEx(hKey, NULL, NULL, &type, (LPBYTE)buf, &cb);
	out.ReleaseBuffer();
	return r == ERROR_SUCCESS;
}

static BOOL RenderCmdReferencesOurPlayer(const CString& cmd)
{
	if (cmd.IsEmpty())
		return FALSE;
	CString s(cmd);
	s.MakeLower();
	return s.Find(_T("oggysebgm")) >= 0;
}

static void RenderUpdateProgIdOpenCommand(HKEY hRoot, const CString& subKey, LPCTSTR szExePath)
{
	CString openKey = subKey + _T("\\shell\\open\\command");
	HKEY hOpen = NULL;
	if (RegOpenKeyEx(hRoot, openKey, 0, KEY_READ | KEY_WRITE, &hOpen) != ERROR_SUCCESS)
		return;
	CString cur;
	if (!RenderRegReadDefaultString(hOpen, cur) || !RenderCmdReferencesOurPlayer(cur)) {
		RegCloseKey(hOpen);
		return;
	}
	CString strCommand;
	strCommand.Format(_T("\"%s\" \"%%1\""), szExePath);
	RegSetValueEx(hOpen, NULL, 0, REG_SZ, (const BYTE*)(LPCTSTR)strCommand,
		(DWORD)((strCommand.GetLength() + 1) * sizeof(TCHAR)));
	RegCloseKey(hOpen);

	CString iconKey = subKey + _T("\\DefaultIcon");
	HKEY hIcon = NULL;
	if (RegCreateKeyEx(hRoot, iconKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hIcon, NULL) == ERROR_SUCCESS) {
		CString strIcon;
		strIcon.Format(_T("%s,0"), szExePath);
		RegSetValueEx(hIcon, NULL, 0, REG_SZ, (const BYTE*)(LPCTSTR)strIcon,
			(DWORD)((strIcon.GetLength() + 1) * sizeof(TCHAR)));
		RegCloseKey(hIcon);
	}
}

// 関連付け対象: 再生できる音声／動画(DirectShow)／プレイリスト。IsDougaVideoFile と揃える。
static const TCHAR* const* RenderAssocExtensions(int* outCount)
{
	static const TCHAR* kExt[] = {
		// 音声
		_T(".mp3"), _T(".mp2"), _T(".mp1"), _T(".rmp"),
		_T(".ogg"), _T(".oga"), _T(".opus"),
		_T(".flac"), _T(".wav"), _T(".wave"),
		_T(".m4a"), _T(".aac"), _T(".wma"),
		_T(".aif"), _T(".aiff"), _T(".aifc"),
		_T(".dsf"), _T(".dff"),
		_T(".tta"), _T(".tak"), _T(".ape"), _T(".wv"),
		// 動画 (PlayList の DirectShow 動画判定と同系)
		_T(".avi"), _T(".mp4"), _T(".m4v"), _T(".mkv"),
		_T(".wmv"), _T(".asf"), _T(".mov"), _T(".qt"),
		_T(".mpg"), _T(".mpeg"), _T(".mpe"), _T(".m1v"),
		_T(".m2v"), _T(".mpv"), _T(".vob"), _T(".ts"),
		_T(".m2ts"), _T(".mts"), _T(".webm"), _T(".ogv"),
		_T(".flv"), _T(".f4v"), _T(".3gp"), _T(".3g2"),
		_T(".divx"), _T(".rm"), _T(".rmvb"),
		// プレイリスト
		_T(".m3u"), _T(".m3u8"), _T(".pls"), _T(".xspf"),
	};
	if (outCount) *outCount = (int)_countof(kExt);
	return kExt;
}

static void RenderMigrateLegacyFileAssociations(LPCTSTR szExePath, LPCTSTR pszNewProgID, const TCHAR* const* extensions, int extCount)
{
	HKEY hClasses = NULL;
	if (RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\Classes"), 0, KEY_READ, &hClasses) == ERROR_SUCCESS) {
		for (DWORD idx = 0;; ++idx) {
			TCHAR name[256];
			DWORD nameLen = _countof(name);
			FILETIME ft;
			if (RegEnumKeyEx(hClasses, idx, name, &nameLen, NULL, NULL, NULL, &ft) != ERROR_SUCCESS)
				break;
			CString sub(name);
			if (sub.Find(_T("oggYSEDbgm")) < 0)
				continue;
			RenderUpdateProgIdOpenCommand(hClasses, sub, szExePath);
		}
		RegCloseKey(hClasses);
	}

	for (int i = 0; i < extCount; ++i) {
		CString extKey = CString(_T("Software\\Classes\\")) + extensions[i];
		TCHAR progid[512] = {};
		DWORD cb = sizeof(progid);
		if (RegGetValue(HKEY_CURRENT_USER, extKey, NULL, RRF_RT_REG_SZ, NULL, progid, &cb) != ERROR_SUCCESS)
			continue;

		CString pid(progid);
		CString cmdKey = CString(_T("Software\\Classes\\")) + pid + _T("\\shell\\open\\command");
		TCHAR cmdBuf[1024] = {};
		cb = sizeof(cmdBuf);
		BOOL hadOurCmd = FALSE;
		if (RegGetValue(HKEY_CURRENT_USER, cmdKey, NULL, RRF_RT_REG_SZ, NULL, cmdBuf, &cb) == ERROR_SUCCESS
			&& RenderCmdReferencesOurPlayer(cmdBuf))
		{
			hadOurCmd = TRUE;
			CString strCommand;
			strCommand.Format(_T("\"%s\" \"%%1\""), szExePath);
			HKEY hCmd = NULL;
			if (RegCreateKeyEx(HKEY_CURRENT_USER, cmdKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hCmd, NULL) == ERROR_SUCCESS) {
				RegSetValueEx(hCmd, NULL, 0, REG_SZ, (const BYTE*)(LPCTSTR)strCommand,
					(DWORD)((strCommand.GetLength() + 1) * sizeof(TCHAR)));
				RegCloseKey(hCmd);
			}
		}

		if (hadOurCmd && (pid.Find(_T("oggYSEDbgm")) >= 0 || _tcsicmp(pid, pszNewProgID) == 0)) {
			RegSetKeyValue(HKEY_CURRENT_USER, extKey, NULL, REG_SZ, pszNewProgID,
				(DWORD)((_tcslen(pszNewProgID) + 1) * sizeof(TCHAR)));
		}
	}
}


BOOL CRender::MySetFileType(LPCTSTR lpExt, LPCTSTR lpDocName, LPCTSTR lpDocType, LPCTSTR lpPath, LPCTSTR lpPath1)
{
	CRegKey reg;

	// lpExtをlpDocNameに関連付ける
	if (reg.SetValue(HKEY_CLASSES_ROOT, lpExt, lpDocName) != ERROR_SUCCESS)
		return FALSE;
	// lpDocName作成
	CString strDocNameTmp = lpDocName;
	CString strIcon = lpPath1; strIcon += ",0";
	if (reg.SetValue(HKEY_CLASSES_ROOT, strDocNameTmp, lpDocType) != ERROR_SUCCESS)
		return FALSE;
	if (reg.SetValue(HKEY_CLASSES_ROOT, strDocNameTmp + _T("\\shell"), _T("open"))
		!= ERROR_SUCCESS)
		return FALSE;
	if (reg.SetValue(HKEY_CLASSES_ROOT, strDocNameTmp + _T("\\shell\\open\\command"),
		lpPath) != ERROR_SUCCESS)
		return FALSE;
	if (reg.SetValue(HKEY_CLASSES_ROOT, strDocNameTmp + _T("\\DefaultIcon"),
		strIcon) != ERROR_SUCCESS)
		return FALSE;

	if (reg.SetValue(HKEY_LOCAL_MACHINE, _T("SOFTWARE\\RegisteredApplications"),
		_T("SOFTWARE\\PrePrayerPowerSoft\\oggYSEDbgm_uni\\Capabilities"),_T("oggYSEDbgm_uni")) != ERROR_SUCCESS)
		return FALSE;
	if (reg.Create(HKEY_LOCAL_MACHINE, _T("SOFTWARE\\PrePrayerPowerSoft\\oggYSEDbgm_uni\\Capabilities")) != ERROR_SUCCESS)
		return FALSE;
	if (reg.SetValue(HKEY_LOCAL_MACHINE, _T("SOFTWARE\\PrePrayerPowerSoft\\oggYSEDbgm_uni\\Capabilities"),
		strDocNameTmp, lpExt) != ERROR_SUCCESS)
		return FALSE;
	strIcon = _T("Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\");
	strIcon += lpExt;
	strIcon += _T("\\UserChoice");
	reg.Open(HKEY_CURRENT_USER, _T(""));
	if(reg.DeleteSubKey(strIcon) != ERROR_SUCCESS)
		return FALSE;
	reg.Close();
	if (reg.SetValue(HKEY_CURRENT_USER, strIcon,
		lpDocName, _T("Progid")) != ERROR_SUCCESS)
		return FALSE;

	// 関連付けが変更された事をシステムに通知
	::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
	return TRUE;
}

extern TCHAR karento2[1024];

void CRender::OnBnClickedCancel4()
{
	// TODO: ここにコントロール通知ハンドラー コードを追加します。
	CString s,ss;
	s = "\"";
	s += karento2;
	s += "oggYSEDbgm_uni.exe\" \"%1\"";
	ss = karento2;
	ss += "oggYSEDbgm_uni.exe";
	int extN = 0;
	const TCHAR* const* legacyExt = RenderAssocExtensions(&extN);
	RenderMigrateLegacyFileAssociations(ss, _T("falcombgm.mediaplayer"), legacyExt, extN);
	const CString openLabel = LL14(L"簡易プレイヤで開く", L"Open with Simple Player", L"Ouvrir avec le lecteur simple", L"Apri con lettore semplice", L"Abrir con reproductor simple", L"간이 플레이어로 열기", L"用简易播放器打开", L"فتح بمشغل بسيط", L"Открыть простым проигрывателем", L"Mit Simple Player öffnen", L"Abrir com leitor simples", L"Openen met eenvoudige speler", L"Otwórz prostym odtwarzaczem", L"Basit oynatıcıyla aç");
	for (int i = 0; i < extN; ++i) {
		CString progId;
		progId.Format(_T("oggYSEDbgm_uni.exe%s"), legacyExt[i]);
		MySetFileType(legacyExt[i], progId, openLabel, s, ss);
	}
	::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
	MessageBox(LL14(
		L"一応関連づけを走らせてみました。\n音声・動画・プレイリスト拡張子に関連をつけました。",
		L"File association attempted.\nAssociated audio, video, and playlist extensions.",
		L"Association de fichiers tentée.\nAudio, vidéo et playlists associés.",
		L"Associazione file tentata.\nAssociati audio, video e playlist.",
		L"Asociación de archivos intentada.\nAsociados audio, vídeo y listas.",
		L"파일 연결을 시도했습니다.\n음성·동영상·재생목록 확장자에 연결했습니다.",
		L"已尝试文件关联。\n已关联音频、视频与播放列表扩展名。",
		L"تمت محاولة ربط الملفات.\nتم ربط امتدادات الصوت والفيديو وقوائم التشغيل.",
		L"Попытка связи файлов.\nСвязаны аудио, видео и плейлисты.",
		L"Dateizuordnung versucht.\nAudio-, Video- und Playlist-Erweiterungen verknuepft.",
		L"Associação de ficheiros tentada.\nAssociados áudio, vídeo e playlists.",
		L"Bestandskoppeling geprobeerd.\nAudio-, video- en playlist-extensies gekoppeld.",
		L"Próbowano powiązania plików.\nPowiązano audio, wideo i playlisty.",
		L"Dosya ilişkilendirme denendi.\nSes, video ve çalma listesi uzantıları ilişkilendirildi."));
	::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
}


void CRender::OnTimer(UINT_PTR nIDEvent)
{
	savedata.ms = m_ms.GetPos();
	{
		const wchar_t* msUnit = LL14(L"ms", L"ms", L"ms", L"ms", L"ms", L"ms", L"毫秒", L"ms", L"мс", L"ms", L"ms", L"ms", L"ms", L"ms");
		CString s; s.Format(L"%d%s", savedata.ms, msUnit);
		m_ms2.SetWindowText(s);
	}
	savedata.ms2 = m_hyouji2.GetPos() * 16;
	{
		const wchar_t* msUnit = LL14(L"ms", L"ms", L"ms", L"ms", L"ms", L"ms", L"毫秒", L"ms", L"мс", L"ms", L"ms", L"ms", L"ms", L"ms");
		CString s2; s2.Format(L"%d%s", savedata.ms2, msUnit);
		m_hyouji3.SetWindowText(s2);
	}
	savedata.eqCodeMs = m_eqCode.GetPos();
	if (savedata.eqCodeMs < 16) savedata.eqCodeMs = 16;
	if (savedata.eqCodeMs > 500) savedata.eqCodeMs = 500;
	{
		const wchar_t* msUnit = LL14(L"ms", L"ms", L"ms", L"ms", L"ms", L"ms", L"毫秒", L"ms", L"мс", L"ms", L"ms", L"ms", L"ms", L"ms");
		CString s3; s3.Format(L"%d%s", savedata.eqCodeMs, msUnit);
		m_eqCodeMs.SetWindowText(s3);
	}
	savedata.wup = w_wups.GetPos()/ 100.0;
	{
		int sv = m_surround.GetPos();
		if (sv < 0) sv = 0;
		if (sv > 100) sv = 100;
		savedata.surround = sv;
		CString ss; ss.Format(L"%d", sv);
		m_surroundVal.SetWindowText(ss);
	}
	CString s;
	{
		const wchar_t* fmt = LL14(L"%1.2lf倍", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lf倍", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx", L"%1.2lfx");
		s.Format(fmt, savedata.wup);
	}
	m_wup.SetWindowText(s);
	if (nIDEvent == 90) {
		KillTimer(90);
		::SetWindowPos(m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		if (renderbase && renderbase->GetSafeHwnd())
			::SetWindowPos(renderbase->m_hWnd, m_hWnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
	CCustomBlurDialogExBase::OnTimer(nIDEvent);
}

void CRender::OnCbnSelchangeCombo2()
{
	int dev = m_soundlist.GetCurSel();
	if (dev < 0) return;
	memcpy(&savedata.soundguid, &slg[dev], sizeof(GUID));
	if (dev == 0)
		savedata.soundguid = { 0,0,0,0 };
	savedata.soundcur = dev;
	if (og)
		RenderRecreateSecondarySound(og);
}

void CRender::OnCbnSelchangeSpeaker()
{
	int s = m_speaker.GetCurSel();
	if (s >= 0 && s <= 5)
		savedata.speaker_layout = s;
	if (og)
		RenderRecreateSecondarySound(og);
}

void CRender::OnBnClickedCheckUpscale()
{
	savedata.upscale_enable = m_upscale.GetCheck() ? 1 : 0;
	if (og)
		RenderRecreateSecondarySound(og);
}


void CRender::OnBnClickedButton1()
{
	// TODO: ここにコントロール通知ハンドラー コードを追加します。
	CZeroFol z(this);
	z.DoModal();
}


void CRender::OnCbnSelchangeCombo3()
{
	int ihz = m_Hz.GetCurSel();
	if (ihz >= 0 && ihz < 12)
		savedata.samples = samp[ihz];
	if (og)
		RenderRecreateSecondarySound(og);
}


HBRUSH CRender::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
#if CCUSTOM_AERO_SUPPORT
	if (CCC_IsAeroEnabled() && CCC_IsWin11())
		return CCustomBlurDialogExBase::OnCtlColor(pDC, pWnd, nCtlColor);
#endif
	HBRUSH hbr = CCustomBlurDialogExBase::OnCtlColor(pDC, pWnd, nCtlColor);

	if (savedata.aero == 1) {
		if (nCtlColor == CTLCOLOR_DLG)
			return m_brDlg;
		if (nCtlColor == CTLCOLOR_STATIC)
		{
			SetBkMode(pDC->m_hDC, TRANSPARENT);
			return m_brDlg;
		}
	}
	return hbr;
}


int CRender::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	if (CCustomBlurDialogExBase::OnCreate(lpCreateStruct) == -1)
		return -1;

#if CCUSTOM_AERO_SUPPORT
	if (CCC_IsWin11())
		return 0;
#endif
	ModifyStyleEx(0, WS_EX_LAYERED);
	SetLayeredWindowAttributes(RGB(255, 0, 0), 0, LWA_COLORKEY);
	m_brDlg.CreateSolidBrush(RGB(255, 0, 0));
	return 0;
}


void CRender::OnMoving(UINT fwSide, LPRECT pRect)
{
	CCustomBlurDialogExBase::OnMoving(fwSide, pRect);
	CRect r;
	GetWindowRect(&r);
	if (savedata.aero && renderbase && renderbase->GetSafeHwnd())
		renderbase->MoveWindow(&r);
	// TODO: ここにメッセージ ハンドラー コードを追加します。
}

int CRender::Create(CWnd* pWnd)
{
	m_pParent = pWnd;
	m_modeless = 1;
	BOOL bret = CCustomBlurDialogExBase::Create(CRender::IDD, pWnd);
#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1 && !CCC_IsWin11())
#else
	if (savedata.aero == 1)
#endif
	{
		ModifyStyleEx(0, WS_EX_LAYERED);
		SetLayeredWindowAttributes(RGB(255, 0, 0), 0, LWA_COLORKEY);
		if (!m_brDlg.GetSafeHandle())
			m_brDlg.CreateSolidBrush(RGB(255, 0, 0));
	}
	if (bret == TRUE)
		ShowWindow(SW_SHOW);
	return bret;
}

void CRender::OnBnClickedCheck3()
{
	const int newAero = m_a.GetCheck() ? 1 : 0;
	if (savedata.aero == newAero)
		return;
	savedata.aero = newAero;
	RefreshAeroMode();
#if CCUSTOM_AERO_SUPPORT
	if (!CCC_IsWin11())
		SyncRenderGrassBackdrop(this);
	else
	{
		ReleaseRenderGrassBackdrop();
		ModifyStyleEx(WS_EX_LAYERED, 0);
	}
#else
	SyncRenderGrassBackdrop(this);
#endif
	Invalidate(FALSE);
	if (og)
		og->PostRefreshAllAeroWindows();
	// mp 再適用で設定が背後へ回るのを防ぐ（Post 後にもう一度手前へ）
	::SetWindowPos(m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	::SetForegroundWindow(m_hWnd);
	if (renderbase && renderbase->GetSafeHwnd())
		::SetWindowPos(renderbase->m_hWnd, m_hWnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void CRender::OnUpdDontAsk()
{
	savedata.updateDontAsk = m_updDontAsk.GetCheck() ? 1 : 0;
	MpPersistSavedataQuick();
}

void CRender::OnUpdAutoYes()
{
	savedata.updateAutoYes = 1;
	MpPersistSavedataQuick();
}

void CRender::OnUpdAutoNo()
{
	savedata.updateAutoYes = 0;
	MpPersistSavedataQuick();
}

void CRender::OnUpdCheckNow()
{
	__int64 sm = 0;
	bool newer = false;
	{
		CWaitCursor wait;
		newer = UpdateCheckIsNewerAvailable(&sm);
	}
	if (newer) {
		m_updAvail.SetWindowText(LL14(
			L"(アップデートあり)", L"(update available)", L"(mise a jour dispo.)", L"(aggiornamento disponibile)",
			L"(actualizacion disponible)", L"(업데이트 있음)", L"(有更新)", L"(يتوفر تحديث)",
			L"(есть обновление)", L"(Update vorhanden)", L"(atualizacao disponivel)", L"(update beschikbaar)",
			L"(jest aktualizacja)", L"(guncelleme var)"));
		m_updAvail.Invalidate(FALSE);
		if (UpdateCheckAskUser(this, sm) == IDYES)
			DoUpdateAndRestart();
	} else {
		m_updAvail.SetWindowText(LL14(
			L"最新です", L"Up to date", L"A jour", L"Aggiornato", L"Actualizado",
			L"최신입니다", L"已是最新", L"محدَّث", L"Актуально", L"Aktuell",
			L"Atualizado", L"Bijgewerkt", L"Aktualne", L"Guncel"));
		m_updAvail.Invalidate(FALSE);
	}
}

LRESULT CRender::OnUpdatePeek(WPARAM wParam, LPARAM)
{
	if (!m_updAvail.GetSafeHwnd())
		return 0;
	if (wParam) {
		m_updAvail.SetWindowText(LL14(
			L"(アップデートあり)", L"(update available)", L"(mise a jour dispo.)", L"(aggiornamento disponibile)",
			L"(actualizacion disponible)", L"(업데이트 있음)", L"(有更新)", L"(يتوفر تحديث)",
			L"(есть обновление)", L"(Update vorhanden)", L"(atualizacao disponivel)", L"(update beschikbaar)",
			L"(jest aktualizacja)", L"(guncelleme var)"));
	} else {
		m_updAvail.SetWindowText(L"");
	}
	m_updAvail.Invalidate(FALSE);
	return 0;
}

LRESULT CRender::OnUpdatePrefs(WPARAM, LPARAM)
{
	if (!m_updDontAsk.GetSafeHwnd())
		return 0;
	m_updDontAsk.SetCheck(savedata.updateDontAsk ? BST_CHECKED : BST_UNCHECKED);
	m_updAutoYes.SetCheck(savedata.updateAutoYes ? BST_CHECKED : BST_UNCHECKED);
	m_updAutoNo.SetCheck(savedata.updateAutoYes ? BST_UNCHECKED : BST_CHECKED);
	m_updDontAsk.Invalidate(FALSE);
	m_updAutoYes.Invalidate(FALSE);
	m_updAutoNo.Invalidate(FALSE);
	return 0;
}

void CRender::OnContextMenu(CWnd* pWnd, CPoint point)
{
	if (pWnd &&
		(pWnd->IsKindOf(RUNTIME_CLASS(CCustomEdit)) ||
		 pWnd->IsKindOf(RUNTIME_CLASS(CCustomComboBox)) ||
		 pWnd->IsKindOf(RUNTIME_CLASS(CCustomSliderCtrl))))
		return;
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
	menu.AddCommand(IDC_RD_HELP,
		LL14(L"操作ガイド", L"Operation guide", L"Guide d'utilisation", L"Guida operativa", L"Guia de operacion",
			L"조작 가이드", L"操作指南", L"دليل التشغيل", L"Руководство", L"Bedienungsanleitung",
			L"Guia de operacao", L"Handleiding", L"Przewodnik", L"İşlem kılavuzu"),
		LL14(L"この画面の操作ガイドを開きます。", L"Open the operation guide for this window.",
			L"Ouvrir le guide de cette fenêtre.", L"Apri la guida di questa finestra.",
			L"Abrir la guia de esta ventana.", L"이 화면의 조작 가이드를 엽니다.",
			L"打开本窗口的操作指南。", L"فتح دليل هذه النافذة.",
			L"Открыть руководство этого окна.", L"Anleitung dieses Fensters öffnen.",
			L"Abrir o guia desta janela.", L"Handleiding van dit venster openen.",
			L"Otworz przewodnik tego okna.", L"Bu pencerenin kılavuzunu ac."));
	CCustomPopupMenu* upd = menu.AddSubMenu(
		LL14(L"アップデート", L"Update", L"Mise a jour", L"Aggiornamento", L"Actualizacion",
			L"업데이트", L"更新", L"تحديث", L"Обновление", L"Aktualisierung",
			L"Atualizacao", L"Update", L"Aktualizacja", L"Guncelleme"),
		LL14(L"次回から尋ねない、自動更新のはい／いいえ、今すぐ確認。",
			L"Don't ask, auto-update Yes/No, and check now.",
			L"Ne plus demander, Oui/Non auto, et verifier maintenant.",
			L"Non chiedere, Si/No auto, e controlla ora.",
			L"No preguntar, Si/No auto, y comprobar ahora.",
			L"다음부터 묻지 않기, 자동 예/아니요, 지금 확인.",
			L"下次不再询问、自动是/否、立即检查。",
			L"عدم السؤال، نعم/لا تلقائي، والتحقق الآن.",
			L"Не спрашивать, Да/Нет авто, проверить сейчас.",
			L"Nicht fragen, Ja/Nein auto, jetzt pruefen.",
			L"Não perguntar, Sim/Não auto, e verificar agora.",
			L"Niet vragen, Ja/Nee auto, en nu controleren.",
			L"Nie pytaj, Tak/Nie auto, sprawdz teraz.",
			L"Bir daha sorma, otomatik Evet/Hayir, simdi denetle."));
	if (upd) {
		upd->AddCheck(ID_RD_UPD_DONTASK,
			LL14(L"次回から尋ねない", L"Don't ask again", L"Ne plus demander", L"Non chiedere piu", L"No preguntar mas",
				L"다음부터 묻지 않기", L"下次不再询问", L"عدم السؤال لاحقاً", L"Больше не спрашивать", L"Nicht mehr fragen",
				L"Não perguntar mais", L"Niet meer vragen", L"Nie pytaj wiecej", L"Bir daha sorma"),
			savedata.updateDontAsk != 0,
			LL14(L"オンだと次の起動で確認を出さず、はい／いいえの選択を使います。",
				L"When on, the next launch skips the prompt and uses Yes or No.",
				L"Si coche, le prochain démarrage n'affiche plus la demande.",
				L"Se attivo, il prossimo avvio non chiede.",
				L"Si esta marcado, el próximo inicio no pregunta.",
				L"켜져 있으면 다음 실행에서 확인을 생략합니다.",
				L"开启后下次启动不再询问。",
				L"إذا كان محدداً يُتخطى السؤال في التشغيل التالي.",
				L"Если включено, следующий запуск не спрашивает.",
				L"Wenn an, fragt der naechste Start nicht.",
				L"Se ligado, a proxima inicialização não pergunta.",
				L"Aan: volgende start vraagt niet.",
				L"Gdy włączone, nastepne uruchomienie nie pyta.",
				L"Aciksa sonraki acilista sorulmaz."));
		CCustomPopupMenu* autoSub = upd->AddSubMenu(
			LL14(L"自動更新", L"Auto-update", L"Mise a jour auto", L"Aggiornamento auto", L"Actualizacion auto",
				L"자동 업데이트", L"自动更新", L"تحديث تلقائي", L"Автообновление", L"Auto-Update",
				L"Atualizacao auto", L"Auto-update", L"Auto-aktualizacja", L"Otomatik guncelleme"),
			LL14(L"次の起動で新しい版があれば入れるか（はい）、入れないか（いいえ）。演奏中はどちらでも入れません。",
				L"Next launch: install a newer build (Yes) or skip (No). Never installs while playing.",
				L"Prochain démarrage: installer (Oui) ou ignorer (Non). Jamais pendant la lecture.",
				L"Prossimo avvio: installa (Si) o ignora (No). Mai durante la riproduzione.",
				L"Proximo inicio: instalar (Si) u omitir (No). Nunca durante la reproducción.",
				L"다음 실행에서 새 버전을 설치(예)하거나 건너뛰기(아니요). 재생 중에는 설치하지 않습니다.",
				L"下次启动安装新版（是）或跳过（否）。播放中绝不安装。",
				L"التشغيل التالي: تثبيت (نعم) أو تخطي (لا). لا أثناء التشغيل.",
				L"Следующий запуск: ставить (Да) или пропустить (Нет). Не во время воспроизведения.",
				L"Naechster Start: installieren (Ja) oder ueberspringen (Nein). Nicht während der Wiedergabe.",
				L"Proxima inicialização: instalar (Sim) ou ignorar (Nao). Nunca durante a reprodução.",
				L"Volgende start: installeren (Ja) of overslaan (Nee). Niet tijdens afspelen.",
				L"Nastepne uruchomienie: zainstaluj (Tak) lub pomin (Nie). Nie podczas odtwarzania.",
				L"Sonraki acilis: kur (Evet) veya atla (Hayir). Çalma sirasinda kurulmaz."));
		if (autoSub) {
			autoSub->AddCheck(ID_RD_UPD_AUTO_YES,
				LL14(L"はい", L"Yes", L"Oui", L"Si", L"Si", L"예", L"是", L"نعم", L"Да", L"Ja", L"Sim", L"Ja", L"Tak", L"Evet"),
				savedata.updateAutoYes != 0);
			autoSub->AddCheck(ID_RD_UPD_AUTO_NO,
				LL14(L"いいえ", L"No", L"Non", L"No", L"No", L"아니요", L"否", L"لا", L"Нет", L"Nein", L"Nao", L"Nee", L"Nie", L"Hayir"),
				savedata.updateAutoYes == 0);
		}
		upd->AddCommand(ID_RD_UPD_CHECKNOW,
			LL14(L"アップデート確認", L"Check for update", L"Verifier la mise a jour", L"Controlla aggiornamento", L"Comprobar actualizacion",
				L"업데이트 확인", L"检查更新", L"تحقق من التحديث", L"Проверить обновление", L"Update pruefen",
				L"Verificar atualizacao", L"Update controleren", L"Sprawdz aktualizacje", L"Guncelleme denetle"),
			LL14(L"今すぐ公式 ZIP を見に行き、新しいものがあれば確認ダイアログを出します。",
				L"Look at the official ZIP now and prompt if a newer build exists.",
				L"Verifier le ZIP officiel maintenant et demander s'il y a plus recent.",
				L"Controlla ora lo ZIP ufficiale e chiedi se c'e una versione nuova.",
				L"Mirar ahora el ZIP oficial y preguntar si hay uno mas nuevo.",
				L"지금 공식 ZIP을 보고 새 버전이 있으면 확인합니다.",
				L"立即查看官方 ZIP，若有新版则弹出确认。",
				L"انظر إلى ZIP الرسمي الآن واسأل إن وُجد إصدار أحدث.",
				L"Сейчас посмотреть официальный ZIP и спросить, если есть новее.",
				L"Jetzt offizielles ZIP pruefen und fragen, wenn neuer.",
				L"Verificar agora o ZIP oficial e perguntar se houver mais novo.",
				L"Nu het officiële ZIP bekijken en vragen als er nieuwer is.",
				L"Sprawdz teraz oficjalne ZIP i zapytaj, jesli jest nowsze.",
				L"Resmi ZIP'e simdi bak, daha yenisi varsa sor."));
	}
	const UINT c = menu.Track(sp, this);
	if (c == IDC_RD_HELP)
		ShowHelpSheet();
	else if (c == ID_RD_UPD_DONTASK) {
		savedata.updateDontAsk = savedata.updateDontAsk ? 0 : 1;
		MpPersistSavedataQuick();
		OnUpdatePrefs(0, 0);
	} else if (c == ID_RD_UPD_AUTO_YES) {
		savedata.updateAutoYes = 1;
		MpPersistSavedataQuick();
		OnUpdatePrefs(0, 0);
	} else if (c == ID_RD_UPD_AUTO_NO) {
		savedata.updateAutoYes = 0;
		MpPersistSavedataQuick();
		OnUpdatePrefs(0, 0);
	} else if (c == ID_RD_UPD_CHECKNOW)
		OnUpdCheckNow();
}

void CRender::OnBnClickedCancel()
{
	bool bSoundChanged = (memcmp(&savedata.soundguid, &m_bakSoundGuid, sizeof(GUID)) != 0 ||
	                      savedata.soundcur != m_bakSoundCur ||
	                      savedata.samples != m_bakSamples ||
	                      savedata.upscale_enable != m_bakUpscale ||
	                      savedata.speaker_layout != m_bakSpeaker ||
	                      savedata.bit24 != m_bakBit24 ||
	                      savedata.bit32 != m_bakBit32);

	bool bFont1Changed = (_tcscmp(savedata.font1, m_bakFont1) != 0);
	bool bFont2Changed = (_tcscmp(savedata.font2, m_bakFont2) != 0);

	savedata.soundguid = m_bakSoundGuid;
	savedata.soundcur = m_bakSoundCur;
	savedata.samples = m_bakSamples;
	savedata.upscale_enable = m_bakUpscale;
	savedata.surround = m_bakSurround;
	savedata.speaker_layout = m_bakSpeaker;
	savedata.bit24 = m_bakBit24;
	savedata.bit32 = m_bakBit32;
	_tcscpy(savedata.font1, m_bakFont1);
	_tcscpy(savedata.font2, m_bakFont2);

	m_24.SetCheck(savedata.bit24);
	m_32bit.SetCheck(savedata.bit32);
	m_upscale.SetCheck(savedata.upscale_enable ? BST_CHECKED : BST_UNCHECKED);
	{
		int sv = savedata.surround;
		if (sv < 0) sv = 0;
		if (sv > 100) sv = 100;
		m_surround.SetPos(sv);
		CString ss; ss.Format(L"%d", sv);
		m_surroundVal.SetWindowText(ss);
	}
	{
		int sp = savedata.speaker_layout;
		if (sp < 0 || sp > 5) sp = 0;
		m_speaker.SetCurSel(sp);
	}
	if (m_soundlist.GetCount() > 0 && savedata.soundcur >= 0 && savedata.soundcur < m_soundlist.GetCount())
		m_soundlist.SetCurSel(savedata.soundcur);
	for (int l = 0; l < 12; l++) {
		if (savedata.samples == samp[l]) {
			m_Hz.SetCurSel(l);
			break;
		}
	}

	if (bSoundChanged && og)
		RenderRecreateSecondarySound(og);

	if (bFont1Changed) {
		DeleteObject(hFont);
		LOGFONT logFont;
		bool has_font1 = false;
		if (_tcslen(savedata.font1) > 0) {
			has_font1 = DeserializeLogFont(savedata.font1, &logFont);
		}
		if (has_font1) {
			logFont.lfHeight *= 4;
			logFont.lfWidth *= 4;
		} else {
			memset(&logFont, 0, sizeof(LOGFONT));
			logFont.lfHeight = 16 * 4;
			logFont.lfWidth = 8 * 4;
			logFont.lfWeight = FW_ULTRABOLD;
			logFont.lfQuality = DRAFT_QUALITY;
			if (_tcslen(savedata.font1) > 0) {
				_tcscpy(logFont.lfFaceName, savedata.font1);
			} else {
				_tcscpy(logFont.lfFaceName, _T("ＭＳ ゴシック"));
			}
		}
		hFont = CreateFontIndirect(&logFont);
		if (og) {
			og->Invalidate();
			og->RedrawWindow();
		}
	}

	if (bFont2Changed && pl) {
		if (pl->m_fontList.GetSafeHandle()) {
			pl->m_fontList.DeleteObject();
		}
		BOOL retfont = FALSE;
		LOGFONT logFont;
		if (_tcslen(savedata.font2) > 0 && DeserializeLogFont(savedata.font2, &logFont)) {
			retfont = pl->m_fontList.CreateFontIndirect(&logFont);
		} else if (_tcslen(savedata.font2) > 0) {
			retfont = pl->m_fontList.CreateFont(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, SHIFTJIS_CHARSET, OUT_TT_PRECIS, CLIP_CHARACTER_PRECIS, DRAFT_QUALITY, DEFAULT_PITCH | FF_SWISS, savedata.font2);
		}
		if (!retfont) {
			retfont = pl->m_fontList.CreateFont(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, SHIFTJIS_CHARSET, OUT_TT_PRECIS, CLIP_CHARACTER_PRECIS, DRAFT_QUALITY, DEFAULT_PITCH | FF_SWISS, _T("メイリオ"));
		}
		if (retfont) {
			pl->m_lc.SetFont(&pl->m_fontList, TRUE);
			pl->m_find.SetFont(&pl->m_fontList, TRUE);
			pl->m_lc.Invalidate();
			pl->m_find.Invalidate();
		}
	}

	const bool bAeroChanged = (savedata.aero != m_bakAero);
	if (bAeroChanged) {
		savedata.aero = m_bakAero;
		m_a.SetCheck(savedata.aero ? BST_CHECKED : BST_UNCHECKED);
		RefreshAeroMode();
#if CCUSTOM_AERO_SUPPORT
		if (!CCC_IsWin11())
			SyncRenderGrassBackdrop(this);
		else
		{
			ReleaseRenderGrassBackdrop();
			ModifyStyleEx(WS_EX_LAYERED, 0);
		}
#else
		SyncRenderGrassBackdrop(this);
#endif
		Invalidate(FALSE);
		if (og)
			og->PostRefreshAllAeroWindows();
	}

	ReleaseRenderGrassBackdrop();
	if (m_modeless)
		CloseModeless();
	else
		CCustomBlurDialogExBase::OnCancel();
}

void CRender::OnCancel()
{
	OnBnClickedCancel();
}

void CRender::OnClose()
{
	OnBnClickedCancel();
}

void CRender::CloseModeless()
{
	if (::IsWindow(GetSafeHwnd()))
		DestroyWindow();
}

void CRender::PostNcDestroy()
{
	CCustomBlurDialogExBase::PostNcDestroy();
	if (g_renderDlg == this)
		g_renderDlg = nullptr;
	if (m_modeless)
		delete this;
}

static void SyncRenderGrassBackdrop(CRender* pRender)
{
	if (!pRender || !pRender->GetSafeHwnd())
		return;
#if CCUSTOM_AERO_SUPPORT
	if (CCC_IsWin11())
	{
		ReleaseRenderGrassBackdrop();
		pRender->ModifyStyleEx(WS_EX_LAYERED, 0);
		return;
	}
#endif
	CRect r;
	pRender->GetWindowRect(&r);
	if (CCC_IsAeroEnabled())
	{
		if (renderbase && !renderbase->GetSafeHwnd())
			ReleaseRenderGrassBackdrop();
		if (!renderbase)
		{
			renderbase = new CImageBase;
			renderbase->Create(NULL);
			renderbase->oya = pRender;
		}
		if (renderbase && renderbase->GetSafeHwnd())
		{
			renderbase->MoveWindow(&r);
			::SetWindowPos(renderbase->m_hWnd, pRender->m_hWnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
		if (!pRender->m_brDlg.GetSafeHandle())
			pRender->m_brDlg.CreateSolidBrush(RGB(255, 0, 0));
		pRender->ModifyStyleEx(0, WS_EX_LAYERED);
		pRender->SetLayeredWindowAttributes(RGB(255, 0, 0), 0, LWA_COLORKEY);
	}
	else
	{
		ReleaseRenderGrassBackdrop();
		pRender->ModifyStyleEx(WS_EX_LAYERED, 0);
	}
}

void CRender::OnBnClickedCheck52()
{
	savedata.speanamode = m_speana.GetCheck();
	savedata.speananum = m_speana_num.GetCurSel();
}

void CRender::OnCbnEditchangeCombo4()
{
	// TODO: ここにコントロール通知ハンドラー コードを追加します。
	m_speana.SetCheck(TRUE);
	savedata.speanamode = m_speana.GetCheck();
	savedata.speananum = m_speana_num.GetCurSel();
}

void CRender::OnCbnSelchangeCombo4()
{
	// TODO: ここにコントロール通知ハンドラー コードを追加します。
	m_speana.SetCheck(TRUE);
	savedata.speanamode = m_speana.GetCheck();
	savedata.speananum = m_speana_num.GetCurSel();
}

void CRender::OnBnClickedCancel5()
{
	// プログラムの実行ファイルパスを取得
	TCHAR szExePath[MAX_PATH];
	GetModuleFileName(NULL, szExePath, MAX_PATH);

	CString strProgID = _T("falcombgm.mediaplayer");
	CString strAppName = LL14(L"Falcom BGM&メディアプレイヤー", L"Falcom BGM&Media Player", L"Falcom BGM et lecteur média", L"Falcom BGM e lettore multimediale", L"Falcom BGM y reproductor multimedia", L"Falcom BGM 미디어 플레이어", L"Falcom BGM 媒体播放器", L"Falcom BGM ومشغل الوسائط", L"Falcom BGM и медиаплеер", L"Falcom BGM & Media Player", L"Falcom BGM e reprodutor multimédia", L"Falcom BGM & media player", L"Falcom BGM i odtwarzacz multimediów", L"Falcom BGM ve medya oynatıcı");

	// 対応拡張子一覧（音声・動画・プレイリスト）
	int extN = 0;
	const TCHAR* const* extensions = RenderAssocExtensions(&extN);

	RenderMigrateLegacyFileAssociations(szExePath, strProgID, extensions, extN);

	HKEY hKey;
	LONG result;

	// 1. ProgIDの登録
	CString strProgIDKey = _T("Software\\Classes\\") + strProgID;
	result = RegCreateKeyEx(HKEY_CURRENT_USER, strProgIDKey, 0, NULL,
		REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
	if (result == ERROR_SUCCESS)
	{
		RegSetValueEx(hKey, NULL, 0, REG_SZ,
			(BYTE*)(LPCTSTR)strAppName,
			(strAppName.GetLength() + 1) * sizeof(TCHAR));
		RegCloseKey(hKey);
	}

	// 2. DefaultIconの設定
	CString strIconKey = strProgIDKey + _T("\\DefaultIcon");
	result = RegCreateKeyEx(HKEY_CURRENT_USER, strIconKey, 0, NULL,
		REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
	if (result == ERROR_SUCCESS)
	{
		CString strIcon;
		strIcon.Format(_T("%s,0"), szExePath);
		RegSetValueEx(hKey, NULL, 0, REG_SZ,
			(BYTE*)(LPCTSTR)strIcon,
			(strIcon.GetLength() + 1) * sizeof(TCHAR));
		RegCloseKey(hKey);
	}

	// 3. shell\open\commandの設定
	CString strCommandKey = strProgIDKey + _T("\\shell\\open\\command");
	result = RegCreateKeyEx(HKEY_CURRENT_USER, strCommandKey, 0, NULL,
		REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
	if (result == ERROR_SUCCESS)
	{
		CString strCommand;
		strCommand.Format(_T("\"%s\" \"%%1\""), szExePath);
		RegSetValueEx(hKey, NULL, 0, REG_SZ,
			(BYTE*)(LPCTSTR)strCommand,
			(strCommand.GetLength() + 1) * sizeof(TCHAR));
		RegCloseKey(hKey);
	}

	// 4. 各拡張子にOpenWithProgidsを設定
	for (int i = 0; i < extN; i++)
	{
		CString strExtKey;
		strExtKey.Format(_T("Software\\Classes\\%s\\OpenWithProgids"), extensions[i]);

		result = RegCreateKeyEx(HKEY_CURRENT_USER, strExtKey, 0, NULL,
			REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
		if (result == ERROR_SUCCESS)
		{
			// 値は空でOK(値の存在自体が意味を持つ)
			RegSetValueEx(hKey, strProgID, 0, REG_NONE, NULL, 0);
			RegCloseKey(hKey);
		}
	}

	// 5. アプリケーションの登録
	CString strAppKey = _T("Software\\") + strAppName;
	result = RegCreateKeyEx(HKEY_CURRENT_USER, strAppKey + _T("\\Capabilities"),
		0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
	if (result == ERROR_SUCCESS)
	{
		CString strDesc = LL14(L"ファルコムゲームBGMのループ再生対応メディアプレイヤー", L"Falcom game BGM loop playback media player", L"Lecteur média pour BGM Falcom avec boucle", L"Lettore media BGM Falcom con loop", L"Reproductor de BGM Falcom con bucle", L"팔콤 게임 BGM 루프 재생 미디어 플레이어", L"支持 Falcom 游戏 BGM 循环播放的媒体播放器", L"مشغل وسائط BGM ألعاب فالكوم مع تكرار", L"Медиаплеер для BGM Falcom с зацикливанием", L"Falcom-Spiel-BGM-Loop-Medienplayer", L"Reprodutor BGM Falcom com loop", L"Falcom BGM loop-mediaspeler", L"Odtwarzacz mediów BGM Falcom z pętlą", L"Falcom oyun BGM döngü medya oynatıcı");
		RegSetValueEx(hKey, _T("ApplicationDescription"), 0, REG_SZ,
			(BYTE*)(LPCTSTR)strDesc,
			(strDesc.GetLength() + 1) * sizeof(TCHAR));
		RegSetValueEx(hKey, _T("ApplicationName"), 0, REG_SZ,
			(BYTE*)(LPCTSTR)strAppName,
			(strAppName.GetLength() + 1) * sizeof(TCHAR));
		RegCloseKey(hKey);
	}

	// 6. ファイル関連付けの登録
	CString strFileAssocKey = strAppKey + _T("\\Capabilities\\FileAssociations");
	result = RegCreateKeyEx(HKEY_CURRENT_USER, strFileAssocKey, 0, NULL,
		REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
	if (result == ERROR_SUCCESS)
	{
		for (int i = 0; i < extN; i++)
		{
			RegSetValueEx(hKey, extensions[i], 0, REG_SZ,
				(BYTE*)(LPCTSTR)strProgID,
				(strProgID.GetLength() + 1) * sizeof(TCHAR));
		}
		RegCloseKey(hKey);
	}

	// 7. Registered Applicationsに登録
	CString strRegAppKey = _T("Software\\RegisteredApplications");
	result = RegCreateKeyEx(HKEY_CURRENT_USER, strRegAppKey, 0, NULL,
		REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
	if (result == ERROR_SUCCESS)
	{
		CString strCapPath = _T("Software\\") + strAppName + _T("\\Capabilities");
		RegSetValueEx(hKey, strAppName, 0, REG_SZ,
			(BYTE*)(LPCTSTR)strCapPath,
			(strCapPath.GetLength() + 1) * sizeof(TCHAR));
		RegCloseKey(hKey);
	}

	// 8. 変更をシステムに通知
	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);

	AfxMessageBox(LL14(
		L"ファイルの関連付け登録が完了しました。\n音声・動画(avi/mp4/mkv/wmv/mov/webm 等)・プレイリストを含めました。",
		L"File association registration completed.\nIncludes audio, video (avi/mp4/mkv/wmv/mov/webm, etc.), and playlists.",
		L"Enregistrement terminé.\nAudio, vidéo (avi/mp4/mkv/…) et playlists inclus.",
		L"Registrazione completata.\nInclusi audio, video (avi/mp4/mkv/…) e playlist.",
		L"Registro completado.\nIncluye audio, vídeo (avi/mp4/mkv/…) y listas.",
		L"파일 연결 등록이 완료되었습니다.\n음성·동영상(avi/mp4/mkv 등)·재생목록을 포함했습니다.",
		L"文件关联注册已完成。\n已包含音频、视频(avi/mp4/mkv 等)与播放列表。",
		L"اكتمل تسجيل ربط الملفات.\nيشمل الصوت والفيديو وقوائم التشغيل.",
		L"Регистрация связи файлов завершена.\nВключены аудио, видео и плейлисты.",
		L"Dateizuordnung abgeschlossen.\nAudio, Video und Playlists eingeschlossen.",
		L"Registo concluído.\nInclui áudio, vídeo e playlists.",
		L"Registratie voltooid.\nAudio, video en playlists inbegrepen.",
		L"Rejestracja zakończona.\nUwzględniono audio, wideo i playlisty.",
		L"Dosya ilişkilendirme kaydı tamamlandı.\nSes, video ve çalma listeleri dahil."), MB_ICONINFORMATION);
}
