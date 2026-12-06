#include "stdafx.h"
#include "ogg.h"
#include "CSasamiMidiScoreDlg.h"
#include "CSasamiFmScoreDlg.h"
#include "CSasamiTextDlg.h"
#include "CSasamiFmVoiceDlg.h"
#include "CCustomPopupMenu.h"
#include "OfflineHelp.h"
#include "CSasamiCmdHelpDlg.h"
#include "CSasamiStaffCore.h"
#include "CSasamiSimpleInputDlg.h"
#include "kb_sasami/source/sasami_write.h"
#include <shlobj.h>

CSasamiTextDlg* CSasamiTextDlg::s_inst = NULL;

IMPLEMENT_DYNAMIC(CSasamiTextDlg, CCustomBlurDialogExBase)

CSasamiTextDlg::CSasamiTextDlg(CWnd* pParent)
	: CCustomBlurDialogExBase(CSasamiTextDlg::IDD, pParent)
	, m_modeFm(0), m_b64Expanded(0), m_b64RefreshLock(FALSE), m_textDirty(0)
	, m_chromeDetail(0)
{
	m_lastOut[0] = 0;
	m_findBuf[0] = 0;
	ScMidiDocClear(&m_midi);
	ScFmDocClear(&m_fm);
}

CSasamiTextDlg::~CSasamiTextDlg() {}

CSasamiTextDlg* CSasamiTextDlg::Instance() { return s_inst; }

void CSasamiTextDlg::OpenOwned(CWnd* owner)
{
	const int created = !(s_inst && ::IsWindow(s_inst->GetSafeHwnd()));
	auto syncFromScore = [&]() {
		if (CSasamiFmScoreDlg* fm = dynamic_cast<CSasamiFmScoreDlg*>(owner))
			fm->PushDocToText();
		else if (CSasamiMidiScoreDlg* sc = dynamic_cast<CSasamiMidiScoreDlg*>(owner))
			sc->PushDocToText();
		else if (CSasamiFmScoreDlg* fm = CSasamiFmScoreDlg::Instance()) {
			if (::IsWindow(fm->GetSafeHwnd()))
				fm->PushDocToText();
		} else if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
			if (::IsWindow(sc->GetSafeHwnd()))
				sc->PushDocToText();
		}
	};
	if (!created) {
		CCC_PresentOwnedHelp(s_inst, owner ? owner : AfxGetMainWnd());
		syncFromScore();
		return;
	}
	s_inst = new CSasamiTextDlg(owner);
	if (!s_inst->Create(IDD_SASAMI_TEXT, owner ? owner : AfxGetMainWnd())) {
		delete s_inst;
		s_inst = NULL;
		return;
	}
	CCC_PresentOwnedHelp(s_inst, owner ? owner : AfxGetMainWnd());
	s_inst->UpdateWindow();
	if (dynamic_cast<CSasamiFmScoreDlg*>(owner) || dynamic_cast<CSasamiMidiScoreDlg*>(owner))
		syncFromScore();
	else if (CSasamiFmScoreDlg* fm = CSasamiFmScoreDlg::Instance()) {
		if (::IsWindow(fm->GetSafeHwnd()))
			fm->PushDocToText();
	} else if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
		if (::IsWindow(sc->GetSafeHwnd()))
			sc->PushDocToText();
	} else {
		const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
		wchar_t* mml = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
			(SIZE_T)mmlCch * sizeof(wchar_t));
		ScFmDoc* fdoc = (ScFmDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScFmDoc));
		ScMidiDoc* doc = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
		if (mml && fdoc && ScSessionLoadLastFm(fdoc, mml, mmlCch) && mml[0]) {
			s_inst->m_modeFm = 1;
			s_inst->m_textFull = mml;
			s_inst->m_b64Expanded = 1;
			s_inst->m_fm = *fdoc;
			s_inst->ApplyB64ViewToEdit();
		} else if (mml && doc && ScSessionLoadLastMidi(doc, mml, mmlCch) && mml[0]) {
			s_inst->m_textFull = mml;
			s_inst->m_b64Expanded = ScMmlContainsVstB64(mml) ? 0 : 1;
			s_inst->ApplyB64ViewToEdit();
		}
		if (fdoc) {
			ScFmDocClear(fdoc);
			HeapFree(GetProcessHeap(), 0, fdoc);
		}
		if (doc) {
			ScMidiDocClear(doc);
			HeapFree(GetProcessHeap(), 0, doc);
		}
		if (mml) HeapFree(GetProcessHeap(), 0, mml);
	}
}

void CSasamiTextDlg::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogExBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_SASAMI_TEXT_EDIT, m_edit);
	DDX_Control(pDX, IDC_SASAMI_TEXT_COMPILE, m_btnCompile);
	DDX_Control(pDX, IDC_SASAMI_TEXT_SAVE, m_btnSave);
	DDX_Control(pDX, IDC_SASAMI_TEXT_OPEN, m_btnOpen);
	DDX_Control(pDX, IDC_SASAMI_TEXT_NEW, m_btnNew);
	DDX_Control(pDX, IDC_SASAMI_TEXT_PLAY, m_btnPlay);
	DDX_Control(pDX, IDC_SASAMI_TEXT_HELP, m_btnHelp);
	DDX_Control(pDX, IDC_SASAMI_TEXT_SCORE, m_btnScore);
	DDX_Control(pDX, IDC_SASAMI_TEXT_MODE, m_btnMode);
	DDX_Control(pDX, IDC_SASAMI_TEXT_VST, m_btnVst);
	DDX_Control(pDX, IDC_SASAMI_TEXT_EXPORT, m_btnExport);
	DDX_Control(pDX, IDC_SASAMI_TEXT_B64FOLD, m_btnB64Fold);
	DDX_Control(pDX, IDC_SASAMI_TEXT_STATUS, m_status);
}

BEGIN_MESSAGE_MAP(CSasamiTextDlg, CCustomBlurDialogExBase)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_CLOSE()
	ON_WM_DESTROY()
	ON_WM_CONTEXTMENU()
	ON_BN_CLICKED(IDC_SASAMI_TEXT_COMPILE, OnBnClickedCompile)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_SAVE, OnBnClickedSave)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_OPEN, OnBnClickedOpen)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_NEW, OnBnClickedNew)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_PLAY, OnBnClickedPlay)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_HELP, OnBnClickedHelp)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_VST, OnBnClickedInsertVst)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_EXPORT, OnBnClickedExport)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_SCORE, OnBnClickedScore)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_MODE, OnBnClickedMode)
	ON_BN_CLICKED(IDC_SASAMI_TEXT_B64FOLD, OnBnClickedB64Fold)
	ON_BN_CLICKED(0x5F81, OnBnClickedFind)
	ON_BN_CLICKED(0x5F82, OnBnClickedGoto)
	ON_BN_CLICKED(0x5F83, OnBnClickedMore)
	ON_EN_CHANGE(IDC_SASAMI_TEXT_EDIT, OnEnChange)
	ON_WM_TIMER()
END_MESSAGE_MAP()

void CSasamiTextDlg::ApplyLang()
{
	CString title = m_modeFm
		? CString(LL14(L"SASAMI テキスト [FM/OPNA]", L"SASAMI Text [FM/OPNA]", L"Texte SASAMI [FM/OPNA]", L"Testo SASAMI [FM/OPNA]", L"Texto SASAMI [FM/OPNA]",
			L"SASAMI 텍스트 [FM/OPNA]", L"SASAMI 文本 [FM/OPNA]", L"نص SASAMI [FM/OPNA]", L"Текст SASAMI [FM/OPNA]", L"SASAMI-Text [FM/OPNA]",
			L"Texto SASAMI [FM/OPNA]", L"SASAMI-tekst [FM/OPNA]", L"Tekst SASAMI [FM/OPNA]", L"SASAMI metin [FM/OPNA]"))
		: CString(LL14(L"SASAMI テキスト [MIDI/MICP]", L"SASAMI Text [MIDI/MICP]", L"Texte SASAMI [MIDI/MICP]", L"Testo SASAMI [MIDI/MICP]", L"Texto SASAMI [MIDI/MICP]",
			L"SASAMI 텍스트 [MIDI/MICP]", L"SASAMI 文本 [MIDI/MICP]", L"نص SASAMI [MIDI/MICP]", L"Текст SASAMI [MIDI/MICP]", L"SASAMI-Text [MIDI/MICP]",
			L"Texto SASAMI [MIDI/MICP]", L"SASAMI-tekst [MIDI/MICP]", L"Tekst SASAMI [MIDI/MICP]", L"SASAMI metin [MIDI/MICP]"));
	SetWindowText(title);
	m_btnCompile.SetWindowText(LL14(L"反映", L"Apply", L"Appliquer", L"Applica", L"Aplicar", L"반영", L"反映", L"تطبيق", L"Применить", L"Übernehmen", L"Aplicar", L"Toepassen", L"Zastosuj", L"Uygula"));
	m_btnSave.SetWindowText(LL14(L"保存", L"Save", L"Enregistrer", L"Salva", L"Guardar", L"저장", L"保存", L"حفظ", L"Сохранить", L"Speichern", L"Salvar", L"Opslaan", L"Zapisz", L"Kaydet"));
	m_btnOpen.SetWindowText(LL14(L"開く", L"Open", L"Ouvrir", L"Apri", L"Abrir", L"열기", L"打开", L"فتح", L"Открыть", L"Öffnen", L"Abrir", L"Openen", L"Otwórz", L"Aç"));
	if (m_btnNew.GetSafeHwnd())
		m_btnNew.SetWindowText(LL14(L"新規", L"New", L"Nouveau", L"Nuovo", L"Nuevo", L"새로", L"新建", L"جديد", L"Новый", L"Neu", L"Novo", L"Nieuw", L"Nowy", L"Yeni"));
	m_btnPlay.SetWindowText(LL14(L"再生確認", L"Preview", L"Aperçu", L"Anteprima", L"Vista previa", L"미리듣기", L"试听", L"معاينة", L"Просмотр", L"Vorschau", L"Prévia", L"Voorbeeld", L"Podgląd", L"Önizle"));
	if (m_btnScore.GetSafeHwnd()) m_btnScore.SetWindowText(LL14(L"\u8b5c\u9762", L"Score", L"Partition", L"Partitura", L"Partitura", L"Score", L"Score", L"Score", L"Score", L"Partitur", L"Partitura", L"Partituur", L"Partytura", L"Skor"));
	if (m_btnMode.GetSafeHwnd()) m_btnMode.SetWindowText(m_modeFm ? L"->MIDI" : L"->FM");
	m_btnHelp.SetWindowText(LL14(L"ヘルプ", L"Help", L"Aide", L"Guida", L"Ayuda", L"도움말", L"帮助", L"مساعدة", L"Справка", L"Hilfe", L"Ajuda", L"Help", L"Pomoc", L"Yardım"));
	m_btnVst.SetWindowText(m_modeFm
		? CString(LL14(L"FM音色編集", L"FM voice edit", L"Note timbre FM", L"Nota voce FM", L"Nota voz FM", L"FM 음색 메모", L"FM音色备注", L"ملاحظة صوت FM", L"Заметка FM", L"FM-Klang-Notiz", L"Nota voz FM", L"FM-klanknotitie", L"Notatka FM", L"FM ses notu"))
		: CString(LL14(L"VST音色挿入", L"Insert VST", L"Insérer VST", L"Inserisci VST", L"Insertar VST", L"VST 삽입", L"插入VST", L"إدراج VST", L"Вставить VST", L"VST einfügen", L"Inserir VST", L"VST invoegen", L"Wstaw VST", L"VST ekle")));
	m_btnExport.SetWindowText(LL14(L"書き出し", L"Export", L"Exporter", L"Esporta", L"Exportar", L"내보내기", L"导出", L"تصدير", L"Экспорт", L"Export", L"Exportar", L"Exporteren", L"Eksport", L"Disa aktar"));
	if (m_btnFind.GetSafeHwnd())
		m_btnFind.SetWindowText(LL14(L"検索", L"Find", L"Rechercher", L"Trova", L"Buscar", L"찾기", L"查找", L"بحث", L"Найти", L"Suchen", L"Localizar", L"Zoeken", L"Znajdź", L"Bul"));
	if (m_btnGoto.GetSafeHwnd())
		m_btnGoto.SetWindowText(LL14(L"行へ", L"Go line", L"Ligne", L"Riga", L"Línea", L"행으로", L"跳到行", L"سطر", L"К строке", L"Zeile", L"Linha", L"Regel", L"Wiersz", L"Satır"));
	if (m_btnMore.GetSafeHwnd())
		m_btnMore.SetWindowText(m_chromeDetail
			? LL14(L"簡易▲", L"Less ▲", L"Moins ▲", L"Meno ▲", L"Menos ▲", L"간단히 ▲", L"精简▲", L"أقل ▲", L"Кратко ▲", L"Weniger ▲", L"Menos ▲", L"Minder ▲", L"Mniej ▲", L"Az ▲")
			: LL14(L"詳細▼", L"More ▼", L"Plus ▼", L"Più ▼", L"Más ▼", L"자세히 ▼", L"详细▼", L"المزيد ▼", L"Ещё ▼", L"Mehr ▼", L"Mais ▼", L"Meer ▼", L"Więcej ▼", L"Daha ▼"));
	UpdateInfoBar();
}

BOOL CSasamiTextDlg::OnInitDialog()
{
	CCustomBlurDialogExBase::OnInitDialog();
	s_inst = this;
	ModifyStyle(0, WS_CLIPCHILDREN);
	EnableAero(FALSE);
	m_edit.SetAeroMode(FALSE);

	auto flatBtn = [](CCustomStandardButton& b) {
		if (!b.GetSafeHwnd()) return;
		b.SetAeroMode(FALSE);
		b.SetFlat(TRUE);
	};
	flatBtn(m_btnOpen); flatBtn(m_btnSave); flatBtn(m_btnNew); flatBtn(m_btnCompile); flatBtn(m_btnPlay);
	flatBtn(m_btnHelp); flatBtn(m_btnVst); flatBtn(m_btnExport);
	if (m_btnScore.GetSafeHwnd()) flatBtn(m_btnScore);
	if (m_btnMode.GetSafeHwnd()) flatBtn(m_btnMode);
	if (m_btnB64Fold.GetSafeHwnd()) flatBtn(m_btnB64Fold);
	auto mkBtn = [&](CCustomStandardButton& b, UINT id, LPCWSTR t) {
		if (!b.GetSafeHwnd())
			b.Create(t, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_PUSHBUTTON, CRect(8, 8, 88, 36), this, id);
		flatBtn(b);
	};
	mkBtn(m_btnFind, 0x5F81, L"Find");
	mkBtn(m_btnGoto, 0x5F82, L"Go");
	mkBtn(m_btnMore, 0x5F83, L"More");
	if (!m_infoBar.GetSafeHwnd()) {
		m_infoBar.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS, CRect(0, 0, 100, 20), this, 0x5F80);
		m_infoBar.SetAeroMode(FALSE);
	}
	m_status.SetAeroMode(FALSE);
	if (m_btnOpen.GetSafeHwnd()) m_btnOpen.SetIcon(IDI_UI_FOLDER);
	if (m_btnSave.GetSafeHwnd()) m_btnSave.SetIcon(IDI_UI_FILE);
	if (m_btnNew.GetSafeHwnd()) m_btnNew.SetIcon(IDI_CTL_PLUS);
	if (m_btnPlay.GetSafeHwnd()) m_btnPlay.SetIcon(IDI_CTL_PLAY);
	if (m_btnExport.GetSafeHwnd()) m_btnExport.SetIcon(IDI_UI_EXPORT);
	if (m_btnHelp.GetSafeHwnd()) m_btnHelp.SetIcon(IDI_UI_HELP);
	m_edit.SetLimitText(4u * 1024u * 1024u);
	m_edit.SetMmlSyntax(TRUE);
	ApplyLang();
	m_textFull = L"; SASAMI MML / MML3\r\n; #1 channel, t120 tempo, cdefgab>c notes\r\n#1\r\nt120\r\nl4 o4\r\ncdef gab>c\r\n";
	m_b64Expanded = 1;
	ApplyB64ViewToEdit();
	m_status.SetWindowText(LL14(
		L"Ctrl+Enter で譜面へ反映。F5 で再生。\nMIDIは #ch / tテンポ / 音符。FMは先頭に OPNA。", L"Ctrl+Enter updates the score. F5 plays.\nMIDI: #ch / tBPM / notes. FM: start with OPNA.",
		L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM. FM: OPNA.",
		L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM。FM: OPNA。", L"MIDI: #ch / tBPM. FM: OPNA.",
		L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM. FM: OPNA.",
		L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM. FM: OPNA.", L"MIDI: #ch / tBPM. FM: OPNA."));
	LayoutChrome();
	RestoreUiGeom();
	ColorizeEdit();
	SetupTooltips();
	UpdateB64FoldButton();
	UpdateInfoBar();
	SetTimer(kTextCaretTimer, 250, NULL);
	return TRUE;
}

void CSasamiTextDlg::LayoutChrome()
{
	if (!::IsWindow(m_hWnd)) return;
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	const int pad = 8;
	const int btnH = 28;
	int y = cap + pad;
	int x = pad;
	const int right = rc.right - pad;
	auto place = [&](CWnd& w, int minW) {
		if (!w.GetSafeHwnd() || !(w.GetStyle() & WS_VISIBLE)) return;
		const int ww = ScChromeButtonWidth(&w, minW, 160);
		if (x > pad && x + ww > right) { y += btnH + 4; x = pad; }
		w.MoveWindow(x, y, ww, btnH);
		x += ww + 4;
	};
	const int detail = m_chromeDetail ? 1 : 0;
	auto vis = [&](CWnd& w, int show) {
		if (!w.GetSafeHwnd()) return;
		w.ShowWindow(show ? SW_SHOW : SW_HIDE);
	};
	vis(m_btnVst, detail);
	vis(m_btnExport, detail);
	vis(m_btnB64Fold, detail && !m_modeFm && ScMmlContainsVstB64(m_textFull));
	vis(m_btnFind, 1);
	vis(m_btnGoto, 1);
	vis(m_btnMore, 1);
	vis(m_infoBar, 1);
	place(m_btnOpen, 64);
	place(m_btnSave, 64);
	place(m_btnNew, 64);
	place(m_btnCompile, 72);
	place(m_btnPlay, 88);
	place(m_btnScore, 64);
	place(m_btnMode, 72);
	place(m_btnFind, 56);
	place(m_btnGoto, 56);
	place(m_btnHelp, 64);
	place(m_btnMore, 64);
	y += btnH + 4;
	x = pad;
	if (detail) {
		place(m_btnVst, 96);
		place(m_btnExport, 72);
		place(m_btnB64Fold, 72);
		y += btnH + 6;
		x = pad;
	}
	if (m_infoBar.GetSafeHwnd()) {
		m_infoBar.MoveWindow(pad, y, max(80, rc.Width() - pad * 2), 20);
		y += 24;
	}
	if (m_status.GetSafeHwnd())
		m_status.MoveWindow(pad, y, max(80, rc.Width() - pad * 2), 22);
	y += 26;
	m_bodyRc.SetRect(pad, y, rc.Width() - pad, rc.Height() - pad);
	if (m_edit.GetSafeHwnd()) m_edit.MoveWindow(m_bodyRc);
	ScStaffRepaintChrome(this, m_bodyRc.top);
}

void CSasamiTextDlg::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogExBase::OnSize(nType, cx, cy);
	if (m_edit.GetSafeHwnd()) LayoutChrome();
}

BOOL CSasamiTextDlg::OnEraseBkgnd(CDC* pDC)
{
	if (!pDC) return TRUE;
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	CRect body(0, cap, rc.right, rc.bottom);
	const int saved = pDC->SaveDC();
	ScStaffExcludeChildWindows(*pDC, this);
	if (body.Height() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), body, RGB(240, 240, 245), 255);
#else
		pDC->FillSolidRect(&body, RGB(240, 240, 245));
#endif
	}
	pDC->RestoreDC(saved);
	return TRUE;
}

void CSasamiTextDlg::OnPaint()
{
	CPaintDC dc(this);
	ScStaffCaptionPaintThenExclude(dc, m_hWnd);
	ScStaffExcludeChildWindows(dc, this);
	CRect rc;
	GetClientRect(&rc);
	const int fillTop = (m_bodyRc.top > 0) ? m_bodyRc.top : CCC_GetCustomCaptionHeight(m_hWnd);
	CRect body(0, fillTop, rc.right, rc.bottom);
	if (body.Height() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(dc.GetSafeHdc(), body, RGB(240, 240, 245), 255);
#else
		dc.FillSolidRect(&body, RGB(240, 240, 245));
#endif
	}
}

void CSasamiTextDlg::RefreshChromeOpaque()
{
	if (!::IsWindow(m_hWnd)) return;
	/* Re-force solid buttons after status/label updates poke acrylic holes. */
	auto flatBtn = [](CCustomStandardButton& b) {
		if (!b.GetSafeHwnd()) return;
		b.SetAeroMode(FALSE);
		b.SetFlat(TRUE);
		b.Invalidate(FALSE);
	};
	flatBtn(m_btnOpen); flatBtn(m_btnSave); flatBtn(m_btnNew); flatBtn(m_btnCompile); flatBtn(m_btnPlay);
	flatBtn(m_btnHelp); flatBtn(m_btnVst); flatBtn(m_btnExport);
	if (m_btnScore.GetSafeHwnd()) flatBtn(m_btnScore);
	if (m_btnMode.GetSafeHwnd()) flatBtn(m_btnMode);
	if (m_btnB64Fold.GetSafeHwnd()) flatBtn(m_btnB64Fold);
	if (m_btnFind.GetSafeHwnd()) flatBtn(m_btnFind);
	if (m_btnGoto.GetSafeHwnd()) flatBtn(m_btnGoto);
	if (m_btnMore.GetSafeHwnd()) flatBtn(m_btnMore);
	if (m_status.GetSafeHwnd()) {
		m_status.SetAeroMode(FALSE);
		m_status.Invalidate(FALSE);
	}
	if (m_infoBar.GetSafeHwnd()) {
		m_infoBar.SetAeroMode(FALSE);
		m_infoBar.Invalidate(FALSE);
	}
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	CRect chrome(0, cap, rc.right, m_bodyRc.top > cap ? m_bodyRc.top : (cap + 70));
	InvalidateRect(&chrome, FALSE);
	RedrawWindow(&chrome, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}


void CSasamiTextDlg::SetupTooltips()
{
	if (!CCustomControlUtility::BeginDialogToolTip(m_tooltip, this, TTS_ALWAYSTIP | TTS_NOPREFIX)) return;
	m_tooltip.SetDelayTime(TTDT_INITIAL, 300);
	m_tooltip.SetDelayTime(TTDT_RESHOW, 80);
	m_tooltip.SetWindowPos(&CWnd::wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	auto tip = [&](CWnd& w, LPCWSTR s) {
		if (!w.GetSafeHwnd() || !s || !s[0]) return;
		wchar_t cls[32] = {};
		::GetClassNameW(w.GetSafeHwnd(), cls, 32);
		if (_wcsicmp(cls, L"Static") == 0)
			w.ModifyStyle(0, SS_NOTIFY);
		m_tooltip.AddTool(&w, s);
	};
	tip(m_btnOpen, LL14(L"MML / テキストを開く", L"Open MML / text", L"Ouvrir MML", L"Apri MML", L"Abrir MML", L"MML 열기", L"打开 MML", L"فتح MML", L"Открыть MML", L"MML öffnen", L"Abrir MML", L"MML openen", L"Otwórz MML", L"MML aç"));
	tip(m_btnSave, LL14(L"MMLとして保存（音は書き出し）", L"Save as MML (audio is Export)", L"Enregistrer MML", L"Salva MML", L"Guardar MML", L"MML 저장", L"保存为 MML", L"حفظ MML", L"Сохранить MML", L"Als MML speichern", L"Salvar MML", L"Opslaan als MML", L"Zapisz MML", L"MML kaydet"));
	tip(m_btnNew, LL14(L"新規 — テキストと譜面を空に", L"New — clear text and score", L"Nouveau", L"Nuovo", L"Nuevo", L"새로", L"新建", L"جديد", L"Новый", L"Neu", L"Novo", L"Nieuw", L"Nowy", L"Yeni"));
	tip(m_btnCompile, LL14(L"譜面へ反映（Ctrl+Enter）。失敗した行を選択", L"Update the score (Ctrl+Enter). Selects the error line", L"Mettre à jour (Ctrl+Entrée)", L"Aggiorna (Ctrl+Invio)", L"Actualizar (Ctrl+Intro)", L"악보 반영 (Ctrl+Enter)", L"反映到谱面（Ctrl+Enter）", L"تحديث (Ctrl+Enter)", L"Обновить (Ctrl+Enter)", L"Aktualisieren (Strg+Enter)", L"Atualizar (Ctrl+Enter)", L"Bijwerken (Ctrl+Enter)", L"Aktualizuj (Ctrl+Enter)", L"Güncelle (Ctrl+Enter)"));
	tip(m_btnPlay, LL14(L"コンパイルして再生（F5）。一覧には載せない", L"Compile and play (F5). Not added to the playlist", L"Compiler et lire (F5)", L"Compila e riproduci (F5)", L"Compilar y reproducir (F5)", L"컴파일 후 재생 (F5)", L"编译并播放（F5）", L"تجميع وتشغيل (F5)", L"Собрать и играть (F5)", L"Kompilieren und spielen (F5)", L"Compilar e tocar (F5)", L"Compileren en afspelen (F5)", L"Kompiluj i odtwórz (F5)", L"Derle ve çal (F5)"));
	tip(m_btnVst, LL14(L"FMは音色編集。MIDIは @VST を挿入", L"FM: voice editor. MIDI: insert @VST", L"FM: timbre. MIDI: @VST", L"FM: voce. MIDI: @VST", L"FM: voz. MIDI: @VST", L"FM 음색 / MIDI @VST", L"FM 音色 / MIDI @VST", L"FM: صوت. MIDI: @VST", L"FM: голос. MIDI: @VST", L"FM: Stimme. MIDI: @VST", L"FM: voz. MIDI: @VST", L"FM: stem. MIDI: @VST", L"FM: głos. MIDI: @VST", L"FM: ses. MIDI: @VST"));
	tip(m_btnExport, LL14(L"コンパイル結果から音声を書き出す", L"Export audio from the compile", L"Exporter l'audio", L"Esporta audio", L"Exportar audio", L"오디오 내보내기", L"导出音频", L"تصدير الصوت", L"Экспорт аудио", L"Audio exportieren", L"Exportar áudio", L"Audio exporteren", L"Eksport audio", L"Ses dışa aktar"));
	tip(m_btnHelp, LL14(L"コマンド説明。Copyで一覧をコピー", L"Command help. Copy copies the list", L"Aide. Copy copie la liste", L"Guida. Copy copia l'elenco", L"Ayuda. Copy copia la lista", L"명령 설명. Copy로 복사", L"命令说明。Copy 复制列表", L"مساعدة", L"Справка", L"Hilfe", L"Ajuda", L"Help", L"Pomoc", L"Yardım"));
	tip(m_btnScore, LL14(L"今のモードの譜面を開く", L"Open the score for this mode", L"Ouvrir la partition", L"Apri la partitura", L"Abrir la partitura", L"악보 열기", L"打开谱面", L"فتح النوتة", L"Открыть партитуру", L"Partitur öffnen", L"Abrir partitura", L"Partituur openen", L"Otwórz partyturę", L"Skoru aç"));
	tip(m_btnMode, LL14(L"MIDI と FM を切り替える", L"Switch MIDI and FM", L"Basculer MIDI / FM", L"Passa MIDI / FM", L"Cambiar MIDI / FM", L"MIDI와 FM 전환", L"切换 MIDI / FM", L"تبديل MIDI / FM", L"Переключить MIDI / FM", L"MIDI / FM umschalten", L"Alternar MIDI / FM", L"MIDI / FM wisselen", L"Przełącz MIDI / FM", L"MIDI / FM değiştir"));
	tip(m_btnB64Fold, LL14(L"長い @VSTSTATEB64 を折る / 開く", L"Fold or expand long @VSTSTATEB64 lines", L"Plier / ouvrir B64", L"Piega / apri B64", L"Plegar / abrir B64", L"B64 접기 / 펼치기", L"折叠 / 展开 B64", L"طي / فتح B64", L"Свернуть / развернуть B64", L"B64 falten / öffnen", L"Dobrar / abrir B64", L"B64 vouwen / openen", L"Zwiń / rozwiń B64", L"B64 katla / aç"));
	tip(m_status, LL14(L"エラーは「行: 内容」。Ctrl+Enter でその行へ", L"Errors show as line: message. Ctrl+Enter jumps there", L"Erreurs: ligne: message", L"Errori: riga: messaggio", L"Errores: línea: mensaje", L"오류는 행: 내용", L"错误为 行: 内容", L"الأخطاء: سطر", L"Ошибки: строка", L"Fehler: Zeile", L"Erros: linha", L"Fouten: regel", L"Błędy: wiersz", L"Hatalar: satır"));
	tip(m_btnFind, LL14(L"検索（Ctrl+F）。F3 で次へ", L"Find (Ctrl+F). F3 next", L"Rechercher (Ctrl+F). F3 suivant", L"Trova (Ctrl+F). F3 successivo", L"Buscar (Ctrl+F). F3 siguiente", L"찾기 (Ctrl+F). F3 다음", L"查找（Ctrl+F）。F3 下一个", L"بحث (Ctrl+F)", L"Найти (Ctrl+F)", L"Suchen (Strg+F). F3 weiter", L"Localizar (Ctrl+F)", L"Zoeken (Ctrl+F)", L"Znajdź (Ctrl+F)", L"Bul (Ctrl+F)"));
	tip(m_btnGoto, LL14(L"指定行へ移動（Ctrl+G）", L"Go to line (Ctrl+G)", L"Aller à la ligne (Ctrl+G)", L"Vai alla riga (Ctrl+G)", L"Ir a la línea (Ctrl+G)", L"행으로 이동 (Ctrl+G)", L"跳到行（Ctrl+G）", L"الانتقال إلى سطر (Ctrl+G)", L"К строке (Ctrl+G)", L"Zur Zeile (Strg+G)", L"Ir à linha (Ctrl+G)", L"Ga naar regel (Ctrl+G)", L"Idź do wiersza (Ctrl+G)", L"Satıra git (Ctrl+G)"));
	tip(m_btnMore, LL14(L"VST / 書き出し / B64 を表示", L"Show VST / export / B64", L"Afficher VST / export / B64", L"Mostra VST / export / B64", L"Mostrar VST / export / B64", L"VST / 내보내기 / B64 표시", L"显示 VST / 导出 / B64", L"إظهار VST / تصدير / B64", L"Показать VST / экспорт / B64", L"VST / Export / B64 zeigen", L"Mostrar VST / export / B64", L"VST / export / B64 tonen", L"Pokaż VST / eksport / B64", L"VST / dışa aktar / B64 göster"));
	tip(m_infoBar, LL14(L"モード・行:列・文字数・未反映", L"Mode, line:col, chars, dirty", L"Mode, ligne:col, caractères", L"Modo, riga:col, caratteri", L"Modo, línea:col, caracteres", L"모드·행:열·글자·미반영", L"模式、行:列、字数、未反映", L"الوضع والسطر", L"Режим, строка", L"Modus, Zeile:Spalte", L"Modo, linha:col", L"Modus, regel:kolom", L"Tryb, wiersz:kol", L"Mod, satır:sütun"));
	CCustomControlUtility::FinalizeDialogToolTip(m_tooltip);
}

void CSasamiTextDlg::RevealErrorLine(int errLine)
{
	if (errLine < 1 || !m_edit.GetSafeHwnd()) return;
	int line = errLine - 1;
	const int n = m_edit.GetLineCount();
	if (n > 0 && line >= n) line = n - 1;
	if (line < 0) return;
	const int idx = m_edit.LineIndex(line);
	if (idx < 0) return;
	int len = m_edit.LineLength(idx);
	if (len < 0) len = 0;
	m_edit.SetSel(idx, idx + len);
	m_edit.SetFocus();
}

BOOL CSasamiTextDlg::PreTranslateMessage(MSG* pMsg)
{
	if (m_tooltip.GetSafeHwnd())
		m_tooltip.RelayEvent(pMsg);
	if (pMsg->message == WM_KEYDOWN) {
		const int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
		const int shift = (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
		if (pMsg->wParam == VK_F5) {
			if (shift) StopPreview();
			else OnBnClickedPlay();
			return TRUE;
		}
		if (ctrl && pMsg->wParam == VK_RETURN) {
			OnBnClickedCompile();
			return TRUE;
		}
		if (ctrl && (pMsg->wParam == 'F' || pMsg->wParam == 'f')) {
			OnBnClickedFind();
			return TRUE;
		}
		if (ctrl && (pMsg->wParam == 'G' || pMsg->wParam == 'g')) {
			OnBnClickedGoto();
			return TRUE;
		}
		if (pMsg->wParam == VK_F3) {
			FindNext(1);
			return TRUE;
		}
	}
	return CCustomBlurDialogExBase::PreTranslateMessage(pMsg);
}

void CSasamiTextDlg::ColorizeEdit()
{
	if (m_edit.GetSafeHwnd()) m_edit.Invalidate(FALSE);
}

void CSasamiTextDlg::SyncTextFullFromEdit()
{
	if (!m_edit.GetSafeHwnd()) return;
	if (!m_b64Expanded) return;
	m_edit.GetWindowText(m_textFull);
}

void CSasamiTextDlg::ApplyB64ViewToEdit()
{
	if (!m_edit.GetSafeHwnd()) return;
	m_b64RefreshLock = TRUE;
	if (m_modeFm || m_b64Expanded || !ScMmlContainsVstB64(m_textFull)) {
		m_edit.SetWindowText(m_textFull);
	} else {
		const int bufCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
		wchar_t* collapsed = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
			(SIZE_T)bufCch * sizeof(wchar_t));
		if (collapsed && ScMmlCollapseVstB64(m_textFull, collapsed, bufCch))
			m_edit.SetWindowText(collapsed);
		else
			m_edit.SetWindowText(m_textFull);
		if (collapsed) HeapFree(GetProcessHeap(), 0, collapsed);
	}
	m_b64RefreshLock = FALSE;
	ColorizeEdit();
	UpdateB64FoldButton();
}

void CSasamiTextDlg::UpdateB64FoldButton()
{
	if (!m_btnB64Fold.GetSafeHwnd()) return;
	const int show = (m_chromeDetail && !m_modeFm && ScMmlContainsVstB64(m_textFull)) ? SW_SHOW : SW_HIDE;
	m_btnB64Fold.ShowWindow(show);
	if (show == SW_HIDE) return;
	m_btnB64Fold.SetWindowText(m_b64Expanded
		? CString(LL14(L"B64▼", L"B64 expand", L"B64 ouvrir", L"B64 apri", L"B64 abrir", L"B64 펼침", L"B64展开", L"B64 فتح", L"B64 раскрыть", L"B64 auf", L"B64 abrir", L"B64 open", L"B64 rozwin", L"B64 ac"))
		: CString(LL14(L"B64▶", L"B64 fold", L"B64 plier", L"B64 piega", L"B64 plegar", L"B64 접기", L"B64折叠", L"B64 طي", L"B64 свернуть", L"B64 zu", L"B64 dobrar", L"B64 dicht", L"B64 zwin", L"B64 katla")));
}

void CSasamiTextDlg::ReloadFullTextFromScore()
{
	CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance();
	if (!sc || !::IsWindow(sc->GetSafeHwnd())) return;
	const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* mml = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)mmlCch * sizeof(wchar_t));
	if (!mml) return;
	if (ScMidiDocToMmlFull(sc->Doc(), mml, mmlCch))
		m_textFull = mml;
	HeapFree(GetProcessHeap(), 0, mml);
}

void CSasamiTextDlg::ScheduleScoreSync()
{
	if (m_b64RefreshLock) return;
	KillTimer(kTextScoreSyncTimer);
	SetTimer(kTextScoreSyncTimer, 600, NULL);
}

void CSasamiTextDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == kTextScoreSyncTimer) {
		KillTimer(kTextScoreSyncTimer);
		if (!m_b64RefreshLock)
			PushTextToScore();
		return;
	}
	if (nIDEvent == kTextCaretTimer) {
		UpdateInfoBar();
		return;
	}
	CCustomBlurDialogExBase::OnTimer(nIDEvent);
}

void CSasamiTextDlg::OnBnClickedB64Fold()
{
	if (m_modeFm) return;
	if (!ScMmlContainsVstB64(m_textFull)) {
		ReloadFullTextFromScore();
		if (!ScMmlContainsVstB64(m_textFull)) return;
	}
	if (m_b64Expanded) {
		SyncTextFullFromEdit();
		m_b64Expanded = 0;
	} else {
		ReloadFullTextFromScore();
		m_b64Expanded = 1;
	}
	ApplyB64ViewToEdit();
	CString st;
	st.Format(L"%s @VSTSTATEB64 / @VSTCTRLB64",
		m_b64Expanded
			? CString(LL14(L"展開中 — 編集可", L"Expanded — editable", L"Ouvert", L"Aperto", L"Abierto", L"펼침", L"已展开", L"مفتوح", L"Развернуто", L"Aufgeklappt", L"Aberto", L"Open", L"Rozwiniete", L"Acik"))
			: CString(LL14(L"折りたたみ中 — 展開で編集", L"Folded — expand to edit blobs", L"Replié", L"Ripiegato", L"Plegado", L"접힘", L"已折叠", L"مطوي", L"Свернуто", L"Eingeklappt", L"Dobrado", L"Ingeklapt", L"Zwiniete", L"Katli")));
	m_status.SetWindowText(st);
	RefreshChromeOpaque();
}

void CSasamiTextDlg::OnEnChange()
{
	if (m_b64RefreshLock) return;
	m_textDirty = 1;
	if (!m_b64Expanded && !m_modeFm && ScMmlContainsVstB64(m_textFull)) {
		m_b64Expanded = 1;
		ApplyB64ViewToEdit();
	}
	SyncTextFullFromEdit();
	UpdateB64FoldButton();
	UpdateInfoBar();
	if (!m_b64RefreshLock)
		ScheduleScoreSync();
}

int CSasamiTextDlg::CompileAndBuild(wchar_t* outPath, int outCch, int* isFm)
{
	SyncTextFullFromEdit();
	CString text = m_textFull;
	wchar_t err[256];
	int errLine = 0;
	/* Mode button is authoritative. Only explicit file tags may override. */
	if (text.Find(L";MIDI") >= 0 || text.Find(L";midi") >= 0 || text.Find(L";MICP") >= 0)
		m_modeFm = 0;
	else if (text.Find(L";FM") >= 0 || text.Find(L";fm") >= 0
		|| text.Find(L"OPNA") >= 0 || text.Find(L"opna") >= 0)
		m_modeFm = 1;
	/* Do NOT sniff MICP/[n] here — that blocked intentional ->FM / FPY export. */
	ApplyLang();
	uint8_t* bin = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, SASAMI_WRITE_MAX);
	if (!bin) return 0;
	uint32_t sz = 0;
	int outFpy2 = 0;
	int outMidiNest = 0;
	if (m_modeFm) {
		if (!ScCompileFmText(text, &m_fm, &errLine, err, 256)) {
			CString s;
			s.Format(LL14(L"%d行: %s", L"L%d: %s", L"L%d : %s", L"Riga %d: %s", L"L%d: %s", L"%d행: %s", L"第%d行: %s", L"سطر %d: %s", L"Стр. %d: %s", L"Z.%d: %s", L"L%d: %s", L"R%d: %s", L"W%d: %s", L"%d. satır: %s"), errLine, err);
			m_status.SetWindowText(s);
			RevealErrorLine(errLine);
			HeapFree(GetProcessHeap(), 0, bin);
			RefreshChromeOpaque();
			return 0;
		}
		SasamiWriteFm* w = (SasamiWriteFm*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SasamiWriteFm));
		if (!w) { HeapFree(GetProcessHeap(), 0, bin); return 0; }
		if (!ScFmDocToWrite(&m_fm, w)) {
			HeapFree(GetProcessHeap(), 0, w);
			const wchar_t* why = ScGetLastWriteErr();
			m_status.SetWindowText(why && why[0] ? CString(why) : CString(LL14(L"FPY\u69cb\u7bc9\u5931\u6557", L"FPY build failed", L"Échec FPY", L"FPY fallito", L"FPY falló", L"FPY 실패", L"FPY失败", L"فشل FPY", L"Ошибка FPY", L"FPY fehlgeschlagen", L"Falha FPY", L"FPY mislukt", L"Błąd FPY", L"FPY başarısız")));
			HeapFree(GetProcessHeap(), 0, bin);
			RefreshChromeOpaque();
			return 0;
		}
		outFpy2 = w->fpy2 ? 1 : 0;
		sz = SasamiBuildFpy(w, bin, SASAMI_WRITE_MAX);
		SasamiWriteFmClear(w);
		HeapFree(GetProcessHeap(), 0, w);
		if (isFm) *isFm = 1;
	} else {
		if (!ScCompileMidiMml(text, &m_midi, &errLine, err, 256)) {
			CString s;
			s.Format(LL14(L"%d行: %s", L"L%d: %s", L"L%d : %s", L"Riga %d: %s", L"L%d: %s", L"%d행: %s", L"第%d行: %s", L"سطر %d: %s", L"Стр. %d: %s", L"Z.%d: %s", L"L%d: %s", L"R%d: %s", L"W%d: %s", L"%d. satır: %s"), errLine, err);
			m_status.SetWindowText(s);
			RevealErrorLine(errLine);
			HeapFree(GetProcessHeap(), 0, bin);
			RefreshChromeOpaque();
			return 0;
		}
		SasamiWriteMidi* w = (SasamiWriteMidi*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SasamiWriteMidi));
		if (!w) { HeapFree(GetProcessHeap(), 0, bin); return 0; }
		if (!ScMidiDocToWrite(&m_midi, w)) {
			HeapFree(GetProcessHeap(), 0, w);
			const wchar_t* why = ScGetLastWriteErr();
			m_status.SetWindowText(why && why[0] ? CString(why) : CString(LL14(L"MPY\u69cb\u7bc9\u5931\u6557", L"MPY build failed", L"Échec MPY", L"MPY fallito", L"MPY falló", L"MPY 실패", L"MPY失败", L"فشل MPY", L"Ошибка MPY", L"MPY fehlgeschlagen", L"Falha MPY", L"MPY mislukt", L"Błąd MPY", L"MPY başarısız")));
			HeapFree(GetProcessHeap(), 0, bin);
			RefreshChromeOpaque();
			return 0;
		}
		outMidiNest = ScDocMaxLoopNest(m_midi.ev, m_midi.evCount, SC_MIDI_CH);
		if (ScMidiDocNeedsMpsmv(&m_midi) || w->isMpw3)
			sz = SasamiBuildMpw3(w, bin, SASAMI_WRITE_MAX);
		else if (outMidiNest > 1)
			sz = SasamiBuildMpw2(w, bin, SASAMI_WRITE_MAX);
		else
			sz = SasamiBuildMpy(w, bin, SASAMI_WRITE_MAX);
		SasamiWriteMidiClear(w);
		HeapFree(GetProcessHeap(), 0, w);
		if (isFm) *isFm = 0;
	}
	if (!sz) {
		m_status.SetWindowText(LL14(L"\u51fa\u529b\u30b5\u30a4\u30ba0", L"Output size 0", L"Taille 0", L"Dimensione 0", L"Tamaño 0", L"크기 0", L"大小为0", L"الحجم 0", L"Размер 0", L"Größe 0", L"Tamanho 0", L"Grootte 0", L"Rozmiar 0", L"Boyut 0"));
		HeapFree(GetProcessHeap(), 0, bin);
		RefreshChromeOpaque();
		return 0;
	}
	wchar_t dir[MAX_PATH];
	GetTempPathW(MAX_PATH, dir);
	if (m_modeFm) {
		_snwprintf_s(outPath, outCch, _TRUNCATE, L"%sogg_sasami_fm.%s", dir, outFpy2 ? L"fpy2" : L"fpy");
		wchar_t prevPath[MAX_PATH];
		_snwprintf_s(prevPath, _TRUNCATE, L"%sogg_sasami_preview.%s", dir, outFpy2 ? L"fpy2" : L"fpy");
		SasamiWriteFileW(prevPath, bin, sz);
	} else if (m_midi.bind.isMpw3)
		_snwprintf_s(outPath, outCch, _TRUNCATE, L"%sogg_sasami_preview.mpsmv", dir);
	else if (outMidiNest > 1)
		_snwprintf_s(outPath, outCch, _TRUNCATE, L"%sogg_sasami_preview.mpw2", dir);
	else
		_snwprintf_s(outPath, outCch, _TRUNCATE, L"%sogg_sasami_preview.mpy", dir);
	if (!SasamiWriteFileW(outPath, bin, sz)) {
		m_status.SetWindowText(LL14(L"\u66f8\u304d\u8fbc\u307f\u5931\u6557", L"Write failed", L"Écriture échouée", L"Scrittura fallita", L"Escritura fallida", L"쓰기 실패", L"写入失败", L"فشل الكتابة", L"Ошибка записи", L"Schreiben fehlgeschlagen", L"Falha ao gravar", L"Schrijven mislukt", L"Zapis nieudany", L"Yazma başarısız"));
		HeapFree(GetProcessHeap(), 0, bin);
		RefreshChromeOpaque();
		return 0;
	}
	if (!m_modeFm && !m_midi.bind.isMpw3) {
		wchar_t alt[MAX_PATH];
		_snwprintf_s(alt, _TRUNCATE, L"%sogg_sasami_preview.mpw2", dir);
		SasamiWriteFileW(alt, bin, sz);
	}
	wcsncpy_s(m_lastOut, outPath, _TRUNCATE);
	HeapFree(GetProcessHeap(), 0, bin);
	CString ok;
	if (m_modeFm) {
		const uint32_t mx = ScFmDocMaxTick(&m_fm);
		const int notes = ScFmDocNoteCount(&m_fm);
		int nLoop = 0, nJump = 0;
		for (int i = 0; i < m_fm.evCount; i++) {
			if (m_fm.ev[i].kind == SC_EV_FM_LOOP_START) nLoop++;
			if (m_fm.ev[i].kind == SC_EV_FM_JUMP) nJump++;
		}
		const int bpm = (int)((13000.0 * 120.0) / (double)max(1, m_fm.tempoT) + 0.5);
		const double sec1 = (mx / (double)SC_PPQN) * (60.0 / max(1, bpm));
		ok.Format(L"OK %uB notes=%d loop|=%d J=%d onePass~%.1fs @%dBPM (native |: cmd13/14) %s",
			sz, notes, nLoop, nJump, sec1, bpm, outPath);
	} else {
		int nLoop = 0, nJump = 0, notes = 0;
		for (int i = 0; i < m_midi.evCount; i++) {
			if (m_midi.ev[i].kind == SC_EV_FM_LOOP_START) nLoop++;
			if (m_midi.ev[i].kind == SC_EV_FM_JUMP) nJump++;
			if (m_midi.ev[i].kind == SC_EV_NOTE) notes++;
		}
		ok.Format(L"OK %uB notes=%d loop|=%d J=%d [%s] (native |: cmd23/24) %s",
			sz, notes, nLoop, nJump,
			m_midi.bind.isMpw3 ? L"MPSMV" : L"MPY", outPath);
	}
	m_status.SetWindowText(ok);
	RefreshChromeOpaque();
	return 1;
}

void CSasamiTextDlg::OnBnClickedCompile()
{
	wchar_t path[MAX_PATH];
	int isFm = 0;
	if (CompileAndBuild(path, MAX_PATH, &isFm)) {
		m_textDirty = 1; /* force text→score even if mirror was clean */
		PushTextToScore();
		PersistSession();
	}
}

void CSasamiTextDlg::OnBnClickedSave()
{
	SyncTextFullFromEdit();
	CString text = m_textFull;
	if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
		if (::IsWindow(sc->GetSafeHwnd()) && ScMmlContainsVstB64(text)) {
			const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
			wchar_t* full = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
				(SIZE_T)mmlCch * sizeof(wchar_t));
			if (full && ScMidiDocToMmlFull(sc->Doc(), full, mmlCch))
				text = full;
			if (full) HeapFree(GetProcessHeap(), 0, full);
		}
	}
	CFileDialog dlg(FALSE, m_modeFm ? L"f" : L"mml",
		m_modeFm ? L"song.f" : L"song.mml",
		OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
		L"MML/Text (*.mml;*.txt;*.dat;*.f)|*.mml;*.txt;*.dat;*.f|All|*.*||",
		this);
	if (dlg.DoModal() != IDOK) return;
	if (!ScSaveTextFileW(dlg.GetPathName(), text))
		m_status.SetWindowText(L"Save MML failed");
	else {
		m_status.SetWindowText(dlg.GetPathName());
		RefreshChromeOpaque();
		if (!m_modeFm) {
			PushTextToScore();
			PersistSession();
		}
	}
}

void CSasamiTextDlg::OnBnClickedOpen()
{
	CFileDialog dlg(TRUE, L"mml", NULL, OFN_FILEMUSTEXIST,
		L"Text/MML/DAT (*.mml;*.mml2;*.mml3;*.m;*.txt;*.dat;*.f)|*.mml;*.mml2;*.mml3;*.m;*.txt;*.dat;*.f|All|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	const int bufCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* buf = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)bufCch * sizeof(wchar_t));
	if (!buf) return;
	CString path = dlg.GetPathName();
	int ok = 0;
	if (path.Right(2).CompareNoCase(L".f") == 0)
		ok = ScExtractOldFToText(path, buf, bufCch);
	else
		ok = ScLoadTextFileW(path, buf, bufCch);
	if (!ok) {
		HeapFree(GetProcessHeap(), 0, buf);
		m_status.SetWindowText(LL14(L"\u8aad\u8fbc\u5931\u6557", L"Load failed", L"Échec lecture", L"Caricamento fallito", L"Carga fallida", L"읽기 실패", L"读取失败", L"فشل التحميل", L"Ошибка чтения", L"Laden fehlgeschlagen", L"Falha ao carregar", L"Laden mislukt", L"Wczytywanie nieudane", L"Yükleme başarısız"));
		return;
	}
	m_edit.SetRedraw(FALSE);
	m_edit.SetWindowText(buf);
	m_textFull = buf;
	m_b64Expanded = ScMmlContainsVstB64(buf) ? 0 : 1;
	ApplyB64ViewToEdit();
	m_edit.SetRedraw(TRUE);
	m_edit.Invalidate(FALSE);
	m_textDirty = 1;
	/* .dat: PC98/OPNA dumps with @n → FM by default. @VST / ;MIDI → MIDI. */
	m_modeFm = 0;
	CString low = path; low.MakeLower();
	const int dot = low.ReverseFind(L'.');
	CString ext = (dot >= 0) ? low.Mid(dot) : L"";
	CString body(buf);
	HeapFree(GetProcessHeap(), 0, buf);
	const int looksFm = (body.Find(L"OPNA") >= 0 || body.Find(L"opna") >= 0 || body.Find(L";FM") >= 0 || body.Find(L";fm") >= 0);
	const int looksVst = (body.Find(L"@VST") >= 0 || body.Find(L"@PROG") >= 0);
	if (ext == L".f" || ext == L".fpy")
		m_modeFm = 1;
	else if (ext == L".m" || ext == L".mml" || ext == L".mml2" || ext == L".mml3" || ext == L".micp")
		m_modeFm = 0;
	else if (ext == L".dat")
		m_modeFm = looksVst ? 0 : 1;
	if (looksFm) m_modeFm = 1;
	if (body.Find(L";MIDI") >= 0 || body.Find(L";MICP") >= 0 || body.Find(L";midi") >= 0)
		m_modeFm = 0;
	ApplyLang();
	CString st;
	if (m_modeFm) {
		wchar_t err[256];
		int errLine = 0;
		if (CompileFmCache(&errLine, err, 256))
			st.Format(L"%s  [FM]  %d events (Score で譜面化)", (LPCTSTR)path, m_fm.evCount);
		else
			st.Format(L"%s  [FM]  compile L%d: %s", (LPCTSTR)path, errLine, err);
	} else {
		st.Format(L"%s  [%s]  (use ->MIDI / ->FM to switch)", (LPCTSTR)path, L"MIDI/MICP");
	}
	m_status.SetWindowText(st);
	ColorizeEdit();
	RefreshChromeOpaque();
}

void CSasamiTextDlg::OnBnClickedPlay()
{
	wchar_t path[MAX_PATH];
	int isFm = 0;
	if (!CompileAndBuild(path, MAX_PATH, &isFm)) return;
	const int tempoT = isFm ? m_fm.tempoT : m_midi.tempoT;
	if (!ScStaffStartHostPreview(path, NULL, tempoT)) {
		m_status.SetWindowText(LL14(L"一時再生に失敗しました", L"Temp preview failed", L"Échec aperçu temporaire", L"Anteprima temporanea non riuscita", L"Falló la vista previa temporal",
			L"임시 미리듣기 실패", L"临时预览失败", L"فشل المعاينة المؤقتة", L"Временное превью не удалось", L"Temporaere Vorschau fehlgeschlagen", L"Falha na prévia temporária", L"Tijdelijke preview mislukt", L"Podgląd tymczasowy nieudany", L"Geçici önizleme başarısız"));
		RefreshChromeOpaque();
		return;
	}
	m_status.SetWindowText(LL14(L"一時再生（プレイリストには載せません）", L"Temp preview (not added to playlist)", L"Aperçu temporaire (pas dans la liste)", L"Anteprima temporanea (non in lista)", L"Vista previa temporal (no se añade a la lista)",
		L"임시 재생(목록에 넣지 않음)", L"临时播放（不加入播放列表）", L"تشغيل مؤقت (لا يُضاف للقائمة)", L"Временное превью (не в плейлист)", L"Temporaere Wiedergabe (nicht in Playlist)", L"Prévia temporária (não entra na lista)", L"Tijdelijke weergave (niet in playlist)", L"Odtwarzanie tymczasowe (bez listy)", L"Geçici çalma (listeye eklenmez)"));
	RefreshChromeOpaque();
}

void CSasamiTextDlg::OnBnClickedHelp()
{
	CSasamiCmdHelpDlg::Show(this, m_modeFm ? CSasamiCmdHelpDlg::kTabFm1 : CSasamiCmdHelpDlg::kTabMidi1);
}

void CSasamiTextDlg::OnBnClickedExport()
{
	wchar_t path[MAX_PATH];
	int isFm = 0;
	if (!CompileAndBuild(path, MAX_PATH, &isFm)) return;
	ScOpenAudioExport(this, path);
}

void CSasamiTextDlg::OnBnClickedInsertVst()
{
	if (m_modeFm) {
		uint8_t v[25];
		memset(v, 0, sizeof(v));
		if (m_fm.voiceCount > 0)
			memcpy(v, m_fm.voices[0], 25);
		CSasamiFmVoiceDlg dlg(this);
		if (dlg.DoEdit(this, v) == IDOK) {
			if (m_fm.voiceCount < 1) m_fm.voiceCount = 1;
			memcpy(m_fm.voices[0], v, 25);
			wchar_t hex[160];
			int pos = 0;
			for (int b = 0; b < 25 && pos + 4 < 160; b++)
				pos += _snwprintf_s(hex + pos, 160 - pos, _TRUNCATE, b ? L" %02X" : L"%02X", v[b]);
			CString ins;
			ins.Format(L"\r\n@VOICEHEX 0 %s\r\n@CV0\r\n", hex);
			SyncTextFullFromEdit();
			m_textFull += ins;
			m_textDirty = 1;
			ApplyB64ViewToEdit();
			ColorizeEdit();
			ScheduleScoreSync();
			m_status.SetWindowText(L"FM voice slot 0 → @VOICEHEX/@CV0 inserted");
		}
		RefreshChromeOpaque();
		return;
	}
	CFileDialog dlg(TRUE, L"vst3", NULL, OFN_FILEMUSTEXIST,
		L"VST (*.vst3;*.dll)|*.vst3;*.dll|All|*.*||", this);
	CString path;
	if (dlg.DoModal() == IDOK)
		path = dlg.GetPathName();
	CString cur;
	m_edit.GetWindowText(cur);
	CString ins;
	if (!path.IsEmpty())
		ins.Format(L"\r\n@VST\"%s\"\r\n@PROG 0\r\n@BANK 0 0\r\n", (LPCTSTR)path);
	else
		ins = L"\r\n@VST\"\"\r\n@PROG 0\r\n@BANK 0 0\r\n";
	cur += ins;
	m_textFull = cur;
	if (!m_b64Expanded && ScMmlContainsVstB64(m_textFull))
		ApplyB64ViewToEdit();
	else {
		m_edit.SetWindowText(cur);
		SyncTextFullFromEdit();
	}
	ColorizeEdit();
	m_status.SetWindowText(L"Inserted @VST/@PROG/@BANK (also assign Tone gauge on MIDI score)");
}

void CSasamiTextDlg::UpdateInfoBar()
{
	if (!m_infoBar.GetSafeHwnd() || !m_edit.GetSafeHwnd()) return;
	int a = 0, b = 0;
	m_edit.GetSel(a, b);
	const int nLine = m_edit.GetLineCount();
	int line0 = m_edit.LineFromChar(a);
	if (line0 < 0) line0 = 0;
	const int lineIdx = m_edit.LineIndex(line0);
	int col = a - (lineIdx >= 0 ? lineIdx : 0) + 1;
	if (col < 1) col = 1;
	const int nch = m_edit.GetWindowTextLength();
	CString s;
	s.Format(LL14(
		L"%s  |  行 %d / %d  列 %d  |  %d 文字  |  %s  |  Ctrl+Enter 反映  F5 再生  Ctrl+F 検索",
		L"%s  |  Line %d / %d  Col %d  |  %d chars  |  %s  |  Ctrl+Enter apply  F5 play  Ctrl+F find",
		L"%s  |  Ligne %d / %d  Col %d  |  %d car.  |  %s  |  Ctrl+Entrée  F5  Ctrl+F",
		L"%s  |  Riga %d / %d  Col %d  |  %d car.  |  %s  |  Ctrl+Invio  F5  Ctrl+F",
		L"%s  |  Línea %d / %d  Col %d  |  %d car.  |  %s  |  Ctrl+Intro  F5  Ctrl+F",
		L"%s  |  행 %d / %d  열 %d  |  %d 글자  |  %s  |  Ctrl+Enter 반영  F5 재생  Ctrl+F 찾기",
		L"%s  |  行 %d / %d  列 %d  |  %d 字  |  %s  |  Ctrl+Enter 反映  F5 播放  Ctrl+F 查找",
		L"%s  |  سطر %d / %d  عمود %d  |  %d  |  %s  |  Ctrl+Enter  F5  Ctrl+F",
		L"%s  |  Стр. %d / %d  Стлб %d  |  %d  |  %s  |  Ctrl+Enter  F5  Ctrl+F",
		L"%s  |  Zeile %d / %d  Sp. %d  |  %d Z.  |  %s  |  Strg+Enter  F5  Strg+F",
		L"%s  |  Linha %d / %d  Col %d  |  %d  |  %s  |  Ctrl+Enter  F5  Ctrl+F",
		L"%s  |  Regel %d / %d  Kol %d  |  %d  |  %s  |  Ctrl+Enter  F5  Ctrl+F",
		L"%s  |  Wiersz %d / %d  Kol %d  |  %d  |  %s  |  Ctrl+Enter  F5  Ctrl+F",
		L"%s  |  Satır %d / %d  Süt %d  |  %d  |  %s  |  Ctrl+Enter  F5  Ctrl+F"),
		m_modeFm ? L"FM/OPNA" : L"MIDI/MICP",
		line0 + 1, nLine, col, nch,
		m_textDirty
			? LL14(L"未反映", L"Unapplied", L"Non appliqué", L"Non applicato", L"Sin aplicar", L"미반영", L"未反映", L"غير مطبّق", L"Не применено", L"Nicht übernommen", L"Não aplicado", L"Niet toegepast", L"Niezastosowane", L"Uygulanmadı")
			: LL14(L"同期済", L"Synced", L"Synchronisé", L"Sincronizzato", L"Sincronizado", L"동기됨", L"已同步", L"متزامن", L"Синхр.", L"Synchron", L"Sincronizado", L"Gesynchroniseerd", L"Zsynchronizowane", L"Eşitlendi"));
	m_infoBar.SetWindowText(s);
}

void CSasamiTextDlg::InsertAtCaret(const wchar_t* s)
{
	if (!s || !m_edit.GetSafeHwnd()) return;
	int a = 0, b = 0;
	m_edit.GetSel(a, b);
	CString t;
	m_edit.GetWindowText(t);
	CString ins(s);
	t = t.Left(a) + ins + t.Mid(b);
	m_edit.SetWindowText(t);
	const int na = a + ins.GetLength();
	m_edit.SetSel(na, na);
	m_edit.SetFocus();
	m_textDirty = 1;
	SyncTextFullFromEdit();
	ColorizeEdit();
	UpdateInfoBar();
	ScheduleScoreSync();
}

void CSasamiTextDlg::FindNext(int wrap)
{
	if (!m_edit.GetSafeHwnd()) return;
	if (!m_findBuf[0]) {
		OnBnClickedFind();
		return;
	}
	CString t;
	m_edit.GetWindowText(t);
	int a = 0, b = 0;
	m_edit.GetSel(a, b);
	int found = t.Find(m_findBuf, b);
	if (found < 0 && wrap)
		found = t.Find(m_findBuf, 0);
	if (found < 0) {
		m_status.SetWindowText(LL14(L"見つかりません", L"Not found", L"Introuvable", L"Non trovato", L"No encontrado", L"없음", L"未找到", L"غير موجود", L"Не найдено", L"Nicht gefunden", L"Não encontrado", L"Niet gevonden", L"Nie znaleziono", L"Bulunamadı"));
		RefreshChromeOpaque();
		return;
	}
	const int n = (int)wcslen(m_findBuf);
	m_edit.SetSel(found, found + n);
	m_edit.SetFocus();
	UpdateInfoBar();
}

void CSasamiTextDlg::StopPreview()
{
	ScStaffStopHostPreview(NULL);
	m_status.SetWindowText(LL14(L"停止（Shift+F5）", L"Stopped (Shift+F5)", L"Arrêté (Shift+F5)", L"Fermato (Shift+F5)", L"Detenido (Shift+F5)", L"정지 (Shift+F5)", L"已停止（Shift+F5）", L"توقف (Shift+F5)", L"Стоп (Shift+F5)", L"Gestoppt (Umschalt+F5)", L"Parado (Shift+F5)", L"Gestopt (Shift+F5)", L"Zatrzymano (Shift+F5)", L"Durdu (Shift+F5)"));
	RefreshChromeOpaque();
}

void CSasamiTextDlg::OnBnClickedFind()
{
	wchar_t buf[128];
	wcsncpy_s(buf, m_findBuf, _TRUNCATE);
	if (CSasamiSimpleInputDlg::AskText(this,
		LL14(L"検索", L"Find", L"Rechercher", L"Trova", L"Buscar", L"찾기", L"查找", L"بحث", L"Найти", L"Suchen", L"Localizar", L"Zoeken", L"Znajdź", L"Bul"),
		LL14(L"検索する文字列", L"Text to find", L"Texte à trouver", L"Testo da trovare", L"Texto a buscar", L"찾을 문자열", L"要查找的文字", L"النص للبحث", L"Текст поиска", L"Suchtext", L"Texto a localizar", L"Te zoeken tekst", L"Tekst do znalezienia", L"Aranacak metin"),
		buf, 128) != IDOK)
		return;
	wcsncpy_s(m_findBuf, buf, _TRUNCATE);
	FindNext(1);
}

void CSasamiTextDlg::OnBnClickedGoto()
{
	int a = 0, b = 0;
	if (m_edit.GetSafeHwnd()) m_edit.GetSel(a, b);
	int cur = m_edit.GetSafeHwnd() ? (m_edit.LineFromChar(a) + 1) : 1;
	if (cur < 1) cur = 1;
	const int maxL = m_edit.GetSafeHwnd() ? m_edit.GetLineCount() : 1;
	int line = cur;
	if (CSasamiSimpleInputDlg::AskNumber(this,
		LL14(L"行へ移動", L"Go to line", L"Aller à la ligne", L"Vai alla riga", L"Ir a la línea", L"행으로 이동", L"跳到行", L"الانتقال إلى سطر", L"К строке", L"Zur Zeile", L"Ir à linha", L"Ga naar regel", L"Idź do wiersza", L"Satıra git"),
		LL14(L"行番号 (1–)", L"Line number (1–)", L"Numéro de ligne (1–)", L"Numero riga (1–)", L"Número de línea (1–)", L"행 번호 (1–)", L"行号 (1–)", L"رقم السطر (1–)", L"Номер строки (1–)", L"Zeilennummer (1–)", L"Número da linha (1–)", L"Regelnummer (1–)", L"Numer wiersza (1–)", L"Satır numarası (1–)"),
		cur, 1, max(1, maxL), &line) != IDOK)
		return;
	RevealErrorLine(line);
	UpdateInfoBar();
}

void CSasamiTextDlg::OnBnClickedMore()
{
	m_chromeDetail = m_chromeDetail ? 0 : 1;
	ApplyLang();
	LayoutChrome();
	RefreshChromeOpaque();
}

void CSasamiTextDlg::OnContextMenu(CWnd* pWnd, CPoint point)
{
	(void)pWnd;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	CCustomPopupMenu* play = menu.AddSubMenu(LL14(
		L"再生", L"Playback", L"Lecture", L"Riproduzione", L"Reproducción",
		L"재생", L"播放", L"تشغيل", L"Воспроизведение", L"Wiedergabe",
		L"Reprodução", L"Afspelen", L"Odtwarzanie", L"Çalma"));
	if (play) {
		play->AddCommand(IDC_SASAMI_TEXT_PLAY, LL14(L"再生確認\tF5", L"Preview\tF5", L"Aperçu\tF5", L"Anteprima\tF5", L"Vista previa\tF5", L"미리듣기\tF5", L"试听\tF5", L"معاينة\tF5", L"Превью\tF5", L"Vorschau\tF5", L"Prévia\tF5", L"Voorbeeld\tF5", L"Podgląd\tF5", L"Önizle\tF5"));
		play->AddCommand(0x5F84, LL14(L"停止\tShift+F5", L"Stop\tShift+F5", L"Arrêt\tShift+F5", L"Stop\tShift+F5", L"Detener\tShift+F5", L"중지\tShift+F5", L"停止\tShift+F5", L"إيقاف\tShift+F5", L"Стоп\tShift+F5", L"Stopp\tShift+F5", L"Parar\tShift+F5", L"Stoppen\tShift+F5", L"Stop\tShift+F5", L"Durdur\tShift+F5"));
		play->AddCommand(IDC_SASAMI_TEXT_COMPILE, LL14(L"譜面へ反映\tCtrl+Enter", L"Apply to score\tCtrl+Enter", L"Appliquer\tCtrl+Entrée", L"Applica\tCtrl+Invio", L"Aplicar\tCtrl+Intro", L"악보 반영\tCtrl+Enter", L"反映到谱面\tCtrl+Enter", L"تطبيق\tCtrl+Enter", L"Применить\tCtrl+Enter", L"Übernehmen\tStrg+Enter", L"Aplicar\tCtrl+Enter", L"Toepassen\tCtrl+Enter", L"Zastosuj\tCtrl+Enter", L"Uygula\tCtrl+Enter"));
	}
	CCustomPopupMenu* ed = menu.AddSubMenu(LL14(
		L"編集", L"Edit", L"Édition", L"Modifica", L"Editar",
		L"편집", L"编辑", L"تحرير", L"Правка", L"Bearbeiten",
		L"Editar", L"Bewerken", L"Edycja", L"Düzen"));
	if (ed) {
		ed->AddCommand(0x5F81, LL14(L"検索…\tCtrl+F", L"Find…\tCtrl+F", L"Rechercher…\tCtrl+F", L"Trova…\tCtrl+F", L"Buscar…\tCtrl+F", L"찾기…\tCtrl+F", L"查找…\tCtrl+F", L"بحث…\tCtrl+F", L"Найти…\tCtrl+F", L"Suchen…\tStrg+F", L"Localizar…\tCtrl+F", L"Zoeken…\tCtrl+F", L"Znajdź…\tCtrl+F", L"Bul…\tCtrl+F"));
		ed->AddCommand(0x5F85, LL14(L"次を検索\tF3", L"Find next\tF3", L"Suivant\tF3", L"Successivo\tF3", L"Siguiente\tF3", L"다음 찾기\tF3", L"查找下一个\tF3", L"التالي\tF3", L"Далее\tF3", L"Weitersuchen\tF3", L"Próximo\tF3", L"Volgende\tF3", L"Następny\tF3", L"Sonraki\tF3"));
		ed->AddCommand(0x5F82, LL14(L"行へ移動…\tCtrl+G", L"Go to line…\tCtrl+G", L"Aller à la ligne…\tCtrl+G", L"Vai alla riga…\tCtrl+G", L"Ir a la línea…\tCtrl+G", L"행으로…\tCtrl+G", L"跳到行…\tCtrl+G", L"إلى سطر…\tCtrl+G", L"К строке…\tCtrl+G", L"Zur Zeile…\tStrg+G", L"Ir à linha…\tCtrl+G", L"Naar regel…\tCtrl+G", L"Do wiersza…\tCtrl+G", L"Satıra git…\tCtrl+G"));
	}
	CCustomPopupMenu* sub = menu.AddSubMenu(LL14(L"挿入", L"Insert", L"Insérer", L"Inserisci", L"Insertar", L"삽입", L"插入", L"إدراج", L"Вставка", L"Einfügen", L"Inserir", L"Invoegen", L"Wstaw", L"Ekle"), L"");
	if (sub) {
		sub->AddCommand(0x5F90, LL14(L"チャンネル #1 + テンポ", L"Channel #1 + tempo", L"Canal #1 + tempo", L"Canale #1 + tempo", L"Canal #1 + tempo", L"채널 #1 + 템포", L"通道 #1 + 速度", L"قناة #1", L"Канал #1", L"Kanal #1 + Tempo", L"Canal #1 + tempo", L"Kanaal #1 + tempo", L"Kanał #1 + tempo", L"Kanal #1 + tempo"));
		sub->AddCommand(0x5F91, LL14(L"音符 cdefgab", L"Notes cdefgab", L"Notes cdefgab", L"Note cdefgab", L"Notas cdefgab", L"음표 cdefgab", L"音符 cdefgab", L"نغمات cdefgab", L"Ноты cdefgab", L"Noten cdefgab", L"Notas cdefgab", L"Noten cdefgab", L"Nuty cdefgab", L"Nota cdefgab"));
		sub->AddCommand(0x5F92, LL14(L"ループ |:2 … :|", L"Loop |:2 … :|", L"Boucle |:2 … :|", L"Loop |:2 … :|", L"Bucle |:2 … :|", L"루프 |:2 … :|", L"循环 |:2 … :|", L"حلقة |:2 … :|", L"Цикл |:2 … :|", L"Schleife |:2 … :|", L"Loop |:2 … :|", L"Lus |:2 … :|", L"Pętla |:2 … :|", L"Döngü |:2 … :|"));
		sub->AddCommand(0x5F93, LL14(L"ドラム @DRUM 1", L"Drum @DRUM 1", L"Batterie @DRUM 1", L"Batteria @DRUM 1", L"Batería @DRUM 1", L"드럼 @DRUM 1", L"鼓组 @DRUM 1", L"طبول @DRUM 1", L"Барабаны @DRUM 1", L"Drum @DRUM 1", L"Bateria @DRUM 1", L"Drum @DRUM 1", L"Perkusja @DRUM 1", L"Davul @DRUM 1"));
		sub->AddCommand(0x5F94, LL14(L"拍子 @METER 4/4", L"Meter @METER 4/4", L"Mesure @METER 4/4", L"Metrica @METER 4/4", L"Compás @METER 4/4", L"박자 @METER 4/4", L"拍号 @METER 4/4", L"إيقاع @METER 4/4", L"Размер @METER 4/4", L"Takt @METER 4/4", L"Compasso @METER 4/4", L"Maatsoort @METER 4/4", L"Metrum @METER 4/4", L"Ölçü @METER 4/4"));
		if (m_modeFm)
			sub->AddCommand(0x5F95, LL14(L"OPNA ヘッダ", L"OPNA header", L"En-tête OPNA", L"Intestazione OPNA", L"Cabecera OPNA", L"OPNA 헤더", L"OPNA 头", L"ترويسة OPNA", L"Заголовок OPNA", L"OPNA-Kopf", L"Cabeçalho OPNA", L"OPNA-kop", L"Nagłówek OPNA", L"OPNA başlığı"));
		else
			sub->AddCommand(IDC_SASAMI_TEXT_VST, LL14(L"VSTコマンド", L"VST commands", L"Commandes VST", L"Comandi VST", L"Comandos VST", L"VST 명령", L"VST命令", L"أوامر VST", L"Команды VST", L"VST-Befehle", L"Comandos VST", L"VST-opdrachten", L"Polecenia VST", L"VST komutları"));
	}
	CCustomPopupMenu* file = menu.AddSubMenu(LL14(
		L"ファイル", L"File", L"Fichier", L"File", L"Archivo",
		L"파일", L"文件", L"ملف", L"Файл", L"Datei",
		L"Arquivo", L"Bestand", L"Plik", L"Dosya"));
	if (file) {
		file->AddCommand(IDC_SASAMI_TEXT_EXPORT, LL14(L"音声書き出し…", L"Audio export…", L"Export audio…", L"Esporta audio…", L"Exportar audio…", L"오디오 내보내기…", L"导出音频…", L"تصدير صوت…", L"Экспорт аудио…", L"Audio exportieren…", L"Exportar audio…", L"Audio exporteren…", L"Eksport audio…", L"Ses dışa aktar…"));
		file->AddCommand(IDC_SASAMI_TEXT_B64FOLD, LL14(L"B64折畳/展開", L"B64 fold/expand", L"B64 plier/ouvrir", L"B64 piega/apri", L"B64 plegar/abrir", L"B64 접기/펼침", L"B64折叠/展开", L"B64 طي/فتح", L"B64 свернуть/развернуть", L"B64 zu/auf", L"B64 dobrar/abrir", L"B64 dicht/open", L"B64 zwin/rozwin", L"B64 katla/ac"));
	}
	menu.AddSeparator();
	menu.AddCommand(IDC_SASAMI_TEXT_HELP, LL14(L"ヘルプ", L"Help", L"Aide", L"Guida", L"Ayuda", L"도움말", L"帮助", L"مساعدة", L"Справка", L"Hilfe", L"Ajuda", L"Help", L"Pomoc", L"Yardım"));
	const UINT cmd = menu.Track(point, this);
	if (!cmd) return;
	if (cmd == 0x5F84) { StopPreview(); return; }
	if (cmd == 0x5F85) { FindNext(1); return; }
	if (cmd == 0x5F90) { InsertAtCaret(L"\r\n#1\r\nt120\r\nl4 o4\r\n"); return; }
	if (cmd == 0x5F91) { InsertAtCaret(L"cdef gab>c\r\n"); return; }
	if (cmd == 0x5F92) { InsertAtCaret(L"|:2 \r\n:|\r\n"); return; }
	if (cmd == 0x5F93) { InsertAtCaret(L"@DRUM 1\r\n"); return; }
	if (cmd == 0x5F94) { InsertAtCaret(L"@METER 4/4\r\n"); return; }
	if (cmd == 0x5F95) { InsertAtCaret(L"OPNA\r\n#1\r\nt120\r\n"); return; }
	PostMessage(WM_COMMAND, cmd);
}

void CSasamiTextDlg::OnClose()
{
	KillTimer(kTextScoreSyncTimer);
	KillTimer(kTextCaretTimer);
	PersistSession();
	/* Open/close without edits must not recompile — expand→fold corrupts engraving. */
	if (m_textDirty) {
		if (m_modeFm) {
			if (CSasamiFmScoreDlg* sc = CSasamiFmScoreDlg::Instance()) {
				if (::IsWindow(sc->GetSafeHwnd()))
					PushTextToScore();
			}
		} else if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
			if (::IsWindow(sc->GetSafeHwnd()))
				PushTextToScore();
		}
	}
	DestroyWindow();
}

void CSasamiTextDlg::OnDestroy()
{
	CCustomBlurDialogExBase::OnDestroy();
}

void CSasamiTextDlg::PostNcDestroy()
{
	if (s_inst == this) s_inst = NULL;
	CCustomBlurDialogExBase::PostNcDestroy();
	delete this;
}


void CSasamiTextDlg::OnBnClickedScore()
{
	if (m_modeFm) {
		wchar_t err[256];
		int errLine = 0;
		if (!CompileFmCache(&errLine, err, 256)) {
			CString st;
			st.Format(L"Cannot open FM score — compile L%d: %s", errLine, err);
			m_status.SetWindowText(st);
			return;
		}
		CSasamiFmScoreDlg::OpenOwned(this);
		return;
	}
	PushTextToScore();
	CSasamiMidiScoreDlg::OpenOwned(this);
}

void CSasamiTextDlg::OnBnClickedNew()
{
	NewDocument();
}

CString CSasamiTextDlg::GetMmlText() const
{
	if (m_b64Expanded && m_edit.GetSafeHwnd()) {
		CString t;
		m_edit.GetWindowText(t);
		return t;
	}
	return m_textFull;
}

void CSasamiTextDlg::SetFmTextFromScore(const wchar_t* text)
{
	if (!text || !m_edit.GetSafeHwnd()) return;
	KillTimer(kTextScoreSyncTimer);
	m_modeFm = 1;
	m_textFull = text;
	m_b64Expanded = 1;
	ApplyB64ViewToEdit();
	m_textDirty = 0;
	ApplyLang();
	ColorizeEdit();
	RefreshChromeOpaque();
	m_status.SetWindowText(L"Text synced from FM score [FM/OPNA]");
}

void CSasamiTextDlg::SetMmlFromScore(const wchar_t* mml)
{
	if (!mml || !m_edit.GetSafeHwnd()) return;
	KillTimer(kTextScoreSyncTimer);
	m_modeFm = 0;
	m_textFull = mml;
	m_b64Expanded = 0;
	ApplyLang();
	ApplyB64ViewToEdit();
	m_textDirty = 0;
	int tracks = 0;
	for (int i = 0; mml[i]; i++)
		if (mml[i] == L'[' && (i == 0 || mml[i - 1] == L'\n' || mml[i - 1] == L'\r'))
			tracks++;
	CString st;
	st.Format(L"Text synced from score (%d track block(s); B64 folded)", tracks);
	m_status.SetWindowText(st);
}

void CSasamiTextDlg::NewDocument()
{
	KillTimer(kTextScoreSyncTimer);
	m_textFull = L"; SASAMI MML / MML3\r\n@METER 4/4\r\n#1\r\nt120\r\nl4 o4\r\n";
	m_b64Expanded = 1;
	ApplyB64ViewToEdit();
	m_textDirty = 0;
	ScMidiDocClear(&m_midi);
	ScFmDocClear(&m_fm);
	ScSessionClearLast();
	if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
		if (::IsWindow(sc->GetSafeHwnd())) {
			ScMidiDoc* empty = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
			if (empty) {
				empty->tempoT = 13000;
				sc->LoadFromDoc(*empty);
				HeapFree(GetProcessHeap(), 0, empty);
			}
		}
	}
	if (CSasamiFmScoreDlg* fm = CSasamiFmScoreDlg::Instance()) {
		if (::IsWindow(fm->GetSafeHwnd())) {
			ScFmDoc* empty = (ScFmDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScFmDoc));
			if (empty) {
				ScFmDocClear(empty);
				static const uint8_t kDefVoice[25] = {
					0x3B, 0x00, 0x00, 0x20, 0x28, 0x20, 0x1A, 0x0D, 0x9F, 0x9E, 0xDE, 0x9E,
					0x05, 0x05, 0x05, 0x05, 0x0F, 0x0B, 0x0C, 0x0B, 0x8A, 0xF6, 0x86, 0xF7, 0x1B
				};
				ScFmAllocVoice(empty, kDefVoice);
				fm->LoadFromDoc(*empty);
				ScFmDocClear(empty);
				HeapFree(GetProcessHeap(), 0, empty);
			}
		}
	}
	m_status.SetWindowText(L"New document");
	ColorizeEdit();
}

void CSasamiTextDlg::PersistUiGeom()
{
	ScSaveWndGeom(this, &savedata.sasamiTextX, &savedata.sasamiTextY,
		&savedata.sasamiTextW, &savedata.sasamiTextH);
}

void CSasamiTextDlg::RestoreUiGeom()
{
	if (!ScRestoreWndGeom(this, savedata.sasamiTextX, savedata.sasamiTextY,
		savedata.sasamiTextW, savedata.sasamiTextH, 640, 400))
		SetWindowPos(NULL, 0, 0, 900, 640, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	LayoutChrome();
}

void CSasamiTextDlg::PersistSession()
{
	PersistUiGeom();
	SyncTextFullFromEdit();
	CString text = m_textFull;
	if (m_modeFm) {
		ScFmDoc* doc = (ScFmDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScFmDoc));
		if (!doc) {
			ScSessionSaveLastFm(&m_fm, text);
			return;
		}
		wchar_t err[128];
		int errLine = 0;
		if (ScCompileFmText(text, doc, &errLine, err, 128))
			ScSessionSaveLastFm(doc, text);
		else
			ScSessionSaveLastFm(&m_fm, text);
		ScFmDocClear(doc);
		HeapFree(GetProcessHeap(), 0, doc);
		return;
	}
	ScMidiDoc* doc = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
	if (!doc) {
		ScSessionSaveLastMidi(&m_midi, text);
		return;
	}
	wchar_t err[128];
	int errLine = 0;
	if (ScCompileMidiMml(text, doc, &errLine, err, 128))
		ScSessionSaveLastMidi(doc, text);
	else
		ScSessionSaveLastMidi(&m_midi, text);
	ScMidiDocClear(doc);
	HeapFree(GetProcessHeap(), 0, doc);
}

int CSasamiTextDlg::CompileFmCache(int* errLine, wchar_t* err, int errCch)
{
	if (!m_modeFm) return 0;
	SyncTextFullFromEdit();
	CString text = m_textFull;
	if (text.IsEmpty()) return 0;
	ScFmDoc tmp;
	ScFmDocClear(&tmp);
	wchar_t localErr[128];
	int localLine = 0;
	wchar_t* emsg = err && errCch > 0 ? err : localErr;
	int emsgCch = err && errCch > 0 ? errCch : 128;
	int* eline = errLine ? errLine : &localLine;
	if (!ScCompileFmText(text, &tmp, eline, emsg, emsgCch))
		return 0;
	if (tmp.voiceCount < 1) {
		static const uint8_t kDefVoice[25] = {
			0x3B, 0x00, 0x00, 0x20, 0x28, 0x20, 0x1A, 0x0D, 0x9F, 0x9E, 0xDE, 0x9E,
			0x05, 0x05, 0x05, 0x05, 0x0F, 0x0B, 0x0C, 0x0B, 0x8A, 0xF6, 0x86, 0xF7, 0x1B
		};
		ScFmAllocVoice(&tmp, kDefVoice);
	}
	ScFmDocClear(&m_fm);
	m_fm = tmp;
	memset(&tmp.ev, 0, sizeof(tmp.ev));
	tmp.evCount = 0;
	return 1;
}

void CSasamiTextDlg::PushTextToScore()
{
	if (!m_textDirty) return;
	if (m_modeFm) {
		wchar_t err[128];
		int errLine = 0;
		if (!CompileFmCache(&errLine, err, 128)) {
			CString s;
			s.Format(LL14(L"%d行: %s", L"L%d: %s", L"L%d : %s", L"Riga %d: %s", L"L%d: %s", L"%d행: %s", L"第%d行: %s", L"سطر %d: %s", L"Стр. %d: %s", L"Z.%d: %s", L"L%d: %s", L"R%d: %s", L"W%d: %s", L"%d. satır: %s"), errLine, err);
			m_status.SetWindowText(s);
			return;
		}
		if (CSasamiFmScoreDlg* sc = CSasamiFmScoreDlg::Instance()) {
			if (::IsWindow(sc->GetSafeHwnd())) {
				sc->LoadFromDoc(m_fm);
				MarkTextSyncedToScore();
				CString st;
				st.Format(LL14(L"テキストを譜面へ反映（%d）", L"Score updated from text (%d)", L"Partition mise à jour (%d)", L"Partitura aggiornata (%d)", L"Partitura actualizada (%d)", L"악보에 반영 (%d)", L"已反映到谱面（%d）", L"تم تحديث النوتة (%d)", L"Партитура обновлена (%d)", L"Partitur aktualisiert (%d)", L"Partitura atualizada (%d)", L"Partituur bijgewerkt (%d)", L"Partytura zaktualizowana (%d)", L"Skor güncellendi (%d)"), m_fm.evCount);
				m_status.SetWindowText(st);
			}
		}
		return;
	}
	SyncTextFullFromEdit();
	CString text = m_textFull;
	ScMidiDoc* doc = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
	if (!doc) return;
	wchar_t err[128];
	int errLine = 0;
	if (!ScCompileMidiMml(text, doc, &errLine, err, 128)) {
		HeapFree(GetProcessHeap(), 0, doc);
		CString s;
		s.Format(LL14(L"%d行: %s", L"L%d: %s", L"L%d : %s", L"Riga %d: %s", L"L%d: %s", L"%d행: %s", L"第%d行: %s", L"سطر %d: %s", L"Стр. %d: %s", L"Z.%d: %s", L"L%d: %s", L"R%d: %s", L"W%d: %s", L"%d. satır: %s"), errLine, err);
		m_status.SetWindowText(s);
		return;
	}
	if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
		if (::IsWindow(sc->GetSafeHwnd()))
			ScMidiDocMergeVstBind(doc, sc->Doc());
	}
	ScMidiDocClear(&m_midi);
	m_midi = *doc;
	memset(&doc->bind, 0, sizeof(doc->bind));
	doc->evCount = 0;
	HeapFree(GetProcessHeap(), 0, doc);
	if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
		if (::IsWindow(sc->GetSafeHwnd())) {
			sc->LoadFromDoc(m_midi);
			m_textDirty = 0;
			m_status.SetWindowText(LL14(L"テキストを譜面へ反映しました", L"Score updated from text", L"Partition mise à jour", L"Partitura aggiornata", L"Partitura actualizada", L"악보에 반영했습니다", L"已反映到谱面", L"تم تحديث النوتة", L"Партитура обновлена", L"Partitur aktualisiert", L"Partitura atualizada", L"Partituur bijgewerkt", L"Partytura zaktualizowana", L"Skor güncellendi"));
		}
	}
}

void CSasamiTextDlg::UseMode(int fm)
{
	if (!m_edit.GetSafeHwnd()) return;
	const int want = fm ? 1 : 0;
	if (m_modeFm == want) {
		ApplyLang();
		return;
	}
	SyncTextFullFromEdit();
	m_modeFm = want;
	if (m_modeFm)
		m_b64Expanded = 1;
	else if (ScMmlContainsVstB64(m_textFull))
		m_b64Expanded = 0;
	ApplyLang();
	ApplyB64ViewToEdit();
	CString s;
	s.Format(L"Mode: %s  (compile uses this)", m_modeFm ? L"FM/OPNA -> .fpy" : L"MIDI/MICP -> .mpw2/3");
	m_status.SetWindowText(s);
	RefreshChromeOpaque();
}

void CSasamiTextDlg::OnBnClickedMode()
{
	UseMode(m_modeFm ? 0 : 1);
}
