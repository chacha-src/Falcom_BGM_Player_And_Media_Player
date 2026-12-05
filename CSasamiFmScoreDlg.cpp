#include "stdafx.h"
#include "ogg.h"
#include "CSasamiFmScoreDlg.h"
#include "CSasamiTextDlg.h"
#include "CSasamiFmVoiceDlg.h"
#include "CSasamiNotePaletteDlg.h"
#include "CSasamiLayoutPaletteDlg.h"
#include "CSasamiSimpleInputDlg.h"
#include "CSasamiStrumDlg.h"
#include "CSasamiNotePropsDlg.h"
#include "CCustomPopupMenu.h"
#include "OfflineHelp.h"
#include "CSasamiCmdHelpDlg.h"
#include "CSasamiScoreArrange.h"
#include "CSasamiAutoArrange.h"
#include "CSasamiPianoRollDlg.h"
#include "CSasamiScoreMidiIn.h"
#include "CSasamiScoreHist.h"
#include "PlayList.h"
#include "VstMidiEngine.h"
#include "kb_sasami/source/sasami_write.h"
#include <shlwapi.h>

#pragma comment(lib, "Shlwapi.lib")

extern CPlayList* pl;

enum { kScFmPreviewTimer = 7102, kScFmMetroTimer = 7103 };

CSasamiFmScoreDlg* CSasamiFmScoreDlg::s_inst = NULL;

static void ScFmDirOfPath(const wchar_t* path, wchar_t* out, int outCch)
{
	if (!out || outCch <= 0) return;
	out[0] = 0;
	if (!path || !path[0]) return;
	wcsncpy_s(out, outCch, path, _TRUNCATE);
	wchar_t* sl = wcsrchr(out, L'\\');
	if (!sl) sl = wcsrchr(out, L'/');
	if (sl) *sl = 0;
	else out[0] = 0;
}

static void ScFmKpiPluginDir(wchar_t* out, int outCch)
{
	if (!out || outCch <= 0) return;
	out[0] = 0;
	wchar_t exe[MAX_PATH];
	if (!GetModuleFileNameW(NULL, exe, MAX_PATH)) return;
	ScFmDirOfPath(exe, out, outCch);
	if (out[0])
		wcsncat_s(out, outCch, L"\\Plugins\\kbsasami", _TRUNCATE);
}

static int ScFmRelativePathForSample(const wchar_t* full, const wchar_t* baseDir, wchar_t* out, int outCch)
{
	if (!full || !full[0] || !out || outCch <= 0) return 0;
	out[0] = 0;
	wchar_t rel[MAX_PATH];
	if (baseDir && baseDir[0] &&
		PathRelativePathToW(rel, baseDir, FILE_ATTRIBUTE_DIRECTORY, full, FILE_ATTRIBUTE_NORMAL) &&
		rel[0] && rel[1] != L':') {
		const wchar_t* p = rel;
		if (p[0] == L'.' && (p[1] == L'\\' || p[1] == L'/')) p += 2;
		wcsncpy_s(out, outCch, p, _TRUNCATE);
		return 1;
	}
	const wchar_t* leaf = wcsrchr(full, L'\\');
	if (!leaf) leaf = wcsrchr(full, L'/');
	wcsncpy_s(out, outCch, leaf ? leaf + 1 : full, _TRUNCATE);
	return out[0] != 0;
}

uint8_t CSasamiFmScoreDlg::MidiToFmNoteByte(int midiNote)
{
	int oct = midiNote / 12 - 1;
	int scale = midiNote % 12;
	if (oct < 0) oct = 0;
	if (oct > 9) oct = 9;
	if (scale < 0) scale = 0;
	if (scale > 11) scale = 11;
	return (uint8_t)(((oct & 0x0F) << 4) | (scale & 0x0F));
}

IMPLEMENT_DYNAMIC(CSasamiFmScoreDlg, CCustomBlurDialogExBase)

CSasamiFmScoreDlg::CSasamiFmScoreDlg(CWnd* pParent)
	: CCustomBlurDialogExBase(CSasamiFmScoreDlg::IDD, pParent)
	, m_curCh(0), m_placeRest(0), m_accidental(0), m_noteCur(NULL), m_sbDrag(0), m_sbDragScroll0(0), m_sbDragAnchor(0), m_bInLayout(FALSE)
	, m_clipN(0), m_clipBase(0), m_clipSpan(0), m_dragLastX(0), m_dragLastY(0), m_histDragPushed(0)
	, m_metroBeat(0)
{
	m_drawCursors.pencil = NULL;
	m_drawCursors.line = NULL;
	m_drawCursors.curve = NULL;
	m_lastOut[0] = 0;
	m_lastHoverSt[0] = 0;
	ScFmDocClear(&m_doc);
	static const uint8_t kDefVoice[25] = {
		0x3B, 0x00, 0x00, 0x20, 0x28, 0x20, 0x1A, 0x0D, 0x9F, 0x9E, 0xDE, 0x9E,
		0x05, 0x05, 0x05, 0x05, 0x0F, 0x0B, 0x0C, 0x0B, 0x8A, 0xF6, 0x86, 0xF7, 0x1B
	};
	ScFmAllocVoice(&m_doc, kDefVoice);
	ScStaffUiInit(&m_ui, SC_FM_TOTAL, 1);
	ScScoreMidiInInit(&m_midiIn);
	ScScoreHistInit(&m_hist);
	ScPianoRollInit(&m_rollView);
}

CSasamiFmScoreDlg::~CSasamiFmScoreDlg()
{
	if (m_noteCur) { ::DestroyCursor(m_noteCur); m_noteCur = NULL; }
	ScStaffDrawCursorsFree(&m_drawCursors);
}

CSasamiFmScoreDlg* CSasamiFmScoreDlg::Instance() { return s_inst; }

void CSasamiFmScoreDlg::OpenOwned(CWnd* owner)
{
	const int created = !(s_inst && ::IsWindow(s_inst->GetSafeHwnd()));
	if (!created) {
		CCC_PresentOwnedHelp(s_inst, owner ? owner : AfxGetMainWnd());
		s_inst->PullDocFromText(1);
		return;
	}
	s_inst = new CSasamiFmScoreDlg(owner);
	CWnd* parent = AfxGetMainWnd();
	if (!parent) parent = owner;
	if (!	s_inst->Create(IDD_SASAMI_FM_SCORE, parent)) {
		delete s_inst;
		s_inst = NULL;
		AfxMessageBox(L"FM Score: Create() failed (check resource IDD_SASAMI_FM_SCORE).", MB_ICONERROR);
		return;
	}
	CCC_PresentOwnedHelp(s_inst, parent);
	s_inst->UpdateWindow();
	s_inst->PostMessage(WM_APP + 63, 0, 0);
}

void CSasamiFmScoreDlg::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogExBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_SASAMI_FM_OPEN, m_btnOpen);
	DDX_Control(pDX, IDC_SASAMI_FM_SAVE, m_btnSave);
	DDX_Control(pDX, IDC_SASAMI_FM_PLAY, m_btnPlay);
	DDX_Control(pDX, IDC_SASAMI_FM_EXPORT, m_btnExport);
	DDX_Control(pDX, IDC_SASAMI_FM_HELP, m_btnHelp);
	DDX_Control(pDX, IDC_SASAMI_FM_TEMPO, m_btnTempo);
	DDX_Control(pDX, IDC_SASAMI_FM_VOICEBTN, m_btnVoice);
	DDX_Control(pDX, IDC_SASAMI_FM_TOOL_PENCIL, m_btnPencil);
	DDX_Control(pDX, IDC_SASAMI_FM_TOOL_ERASE, m_btnErase);
	DDX_Control(pDX, IDC_SASAMI_FM_TOOL_SEL, m_btnSel);
	DDX_Control(pDX, IDC_SASAMI_FM_PAL, m_btnPal);
	DDX_Control(pDX, IDC_SASAMI_FM_PROP_UPD, m_btnPropUpd);
	DDX_Control(pDX, IDC_SASAMI_FM_PROP_NOTE, m_edNote);
	DDX_Control(pDX, IDC_SASAMI_FM_PROP_GT, m_edGt);
	DDX_Control(pDX, IDC_SASAMI_FM_PROP_VEL, m_edVel);
	DDX_Control(pDX, IDC_SASAMI_FM_CH, m_ch);
	DDX_Control(pDX, IDC_SASAMI_FM_STATUS, m_status);
	DDX_Control(pDX, IDC_SASAMI_FM_MARK, m_btnMark);
	DDX_Control(pDX, IDC_SASAMI_FM_LOOPA, m_btnLoopA);
	DDX_Control(pDX, IDC_SASAMI_FM_LOOPB, m_btnLoopB);
	DDX_Control(pDX, IDC_SASAMI_FM_LOOPCLR, m_btnLoopClr);
	DDX_Control(pDX, IDC_SASAMI_FM_SHOWALL, m_btnShowAll);
	DDX_Control(pDX, IDC_SASAMI_FM_TEXT, m_btnText);
	DDX_Control(pDX, IDC_SASAMI_FM_ARR, m_btnArr);
	DDX_Control(pDX, IDC_SASAMI_FM_LAYOUT, m_btnLayout);
	DDX_Control(pDX, IDC_SASAMI_FM_ROLL, m_btnRoll);
	DDX_Control(pDX, IDC_SASAMI_FM_INDEV, m_midiInDev);
	DDX_Control(pDX, IDC_SASAMI_FM_INMODE, m_midiInMode);
	DDX_Control(pDX, IDC_SASAMI_STRIP_KIND0, m_stripKind0);
	DDX_Control(pDX, IDC_SASAMI_STRIP_KIND1, m_stripKind1);
	DDX_Control(pDX, IDC_SASAMI_STRIP_KIND2, m_stripKind2);
	DDX_Control(pDX, IDC_SASAMI_STRIP_DRAW, m_stripDraw);
	DDX_Control(pDX, IDC_SASAMI_STRIP_LANES, m_stripLanes);
	DDX_Control(pDX, IDC_SASAMI_STRIP_STEP, m_stripStep);
	DDX_Control(pDX, IDC_SASAMI_SCORE_HELPBAR, m_helpBar);
}

BEGIN_MESSAGE_MAP(CSasamiFmScoreDlg, CCustomBlurDialogExBase)
	ON_WM_PAINT()
	ON_WM_ACTIVATE()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_CLOSE()
	ON_WM_DESTROY()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_LBUTTONDBLCLK()
	ON_WM_MOUSEMOVE()
	ON_WM_SETCURSOR()
	ON_WM_MOUSEWHEEL()
	ON_WM_HSCROLL()
	ON_WM_VSCROLL()
	ON_WM_CONTEXTMENU()
	ON_WM_TIMER()
	ON_BN_CLICKED(IDC_SASAMI_FM_OPEN, OnBnClickedOpen)
	ON_BN_CLICKED(IDC_SASAMI_FM_SAVE, OnBnClickedSave)
	ON_BN_CLICKED(IDC_SASAMI_FM_PLAY, OnBnClickedPlay)
	ON_BN_CLICKED(IDC_SASAMI_FM_EXPORT, OnBnClickedExport)
	ON_BN_CLICKED(IDC_SASAMI_FM_HELP, OnBnClickedHelp)
	ON_BN_CLICKED(IDC_SASAMI_FM_TEMPO, OnBnClickedTempo)
	ON_BN_CLICKED(IDC_SASAMI_FM_VOICEBTN, OnBnClickedVoice)
	ON_BN_CLICKED(IDC_SASAMI_FM_TOOL_PENCIL, OnBnClickedPencil)
	ON_BN_CLICKED(IDC_SASAMI_FM_TOOL_ERASE, OnBnClickedErase)
	ON_BN_CLICKED(IDC_SASAMI_FM_TOOL_SEL, OnBnClickedSel)
	ON_BN_CLICKED(IDC_SASAMI_FM_PAL, OnBnClickedPal)
	ON_BN_CLICKED(IDC_SASAMI_FM_PROP_UPD, OnBnClickedPropUpd)
	ON_BN_CLICKED(IDC_SASAMI_FM_MARK, OnBnClickedMark)
	ON_BN_CLICKED(IDC_SASAMI_FM_LOOPA, OnBnClickedLoopA)
	ON_BN_CLICKED(IDC_SASAMI_FM_LOOPB, OnBnClickedLoopB)
	ON_BN_CLICKED(IDC_SASAMI_FM_LOOPCLR, OnBnClickedLoopClr)
	ON_BN_CLICKED(IDC_SASAMI_FM_SHOWALL, OnBnClickedShowAll)
	ON_BN_CLICKED(IDC_SASAMI_FM_TEXT, OnBnClickedText)
	ON_BN_CLICKED(IDC_SASAMI_FM_ARR, OnBnClickedArr)
	ON_BN_CLICKED(IDC_SASAMI_FM_LAYOUT, OnBnClickedLayout)
	ON_BN_CLICKED(IDC_SASAMI_FM_ROLL, OnBnClickedRoll)
	ON_CBN_SELCHANGE(IDC_SASAMI_FM_INDEV, OnCbnMidiIn)
	ON_CBN_SELCHANGE(IDC_SASAMI_FM_INMODE, OnCbnMidiIn)
	ON_CBN_SELCHANGE(IDC_SASAMI_FM_CH, OnCbnSelchangeCh)
	ON_MESSAGE(WM_SASAMI_SCORE_MIDI, OnScoreMidi)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_KIND0, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_KIND1, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_KIND2, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_HGT0, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_HGT1, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_HGT2, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_DRAW, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_LANES, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_STRIP_STEP, OnCbnStrip)
	ON_CBN_SELCHANGE(IDC_SASAMI_PASTE_MODE, OnCbnPasteMode)
	ON_WM_KEYDOWN()
	ON_MESSAGE(WM_SASAMI_PAL_DUR, OnPalDur)
	ON_MESSAGE(WM_SASAMI_PAL_QUERY_STATE, OnPalQueryState)
	ON_MESSAGE(WM_SASAMI_PAL_LAYOUT, OnPalLayout)
	ON_MESSAGE(WM_SASAMI_NOTE_PROPS, OnNoteProps)
	ON_MESSAGE(WM_APP + 61, OnDeferredInit)
	ON_MESSAGE(WM_APP + 63, OnDeferredSession)
END_MESSAGE_MAP()

void CSasamiFmScoreDlg::ApplyLang()
{
	SetWindowText(LL14(L"SASAMI FM譜面", L"SASAMI FM Score", L"Partition FM SASAMI", L"Partitura FM SASAMI", L"Partitura FM SASAMI",
		L"SASAMI FM 악보", L"SASAMI FM 谱面", L"نتيجة SASAMI FM", L"Партитура SASAMI FM", L"SASAMI FM-Partitur",
		L"Partitura FM SASAMI", L"SASAMI FM-partituur", L"Partytura SASAMI FM", L"SASAMI FM Skor"));
	m_btnOpen.SetWindowText(LL14(L"開く", L"Open", L"Ouvrir", L"Apri", L"Abrir",
		L"열기", L"打开", L"فتح", L"Открыть", L"Öffnen", L"Abrir", L"Openen", L"Otwórz", L"Aç"));
	m_btnSave.SetWindowText(LL14(L"保存", L"Save", L"Enregistrer", L"Salva", L"Guardar",
		L"저장", L"保存", L"حفظ", L"Сохранить", L"Speichern", L"Salvar", L"Opslaan", L"Zapisz", L"Kaydet"));
	m_btnPlay.SetWindowText(LL14(L"再生確認", L"Preview", L"Aperçu", L"Anteprima", L"Vista previa",
		L"미리듣기", L"试听", L"معاينة", L"Просмотр", L"Vorschau", L"Prévia", L"Voorbeeld", L"Podgląd", L"Önizle"));
	m_btnExport.SetWindowText(LL14(L"書き出し", L"Export", L"Exporter", L"Esporta", L"Exportar",
		L"내보내기", L"导出", L"تصدير", L"Экспорт", L"Exportieren", L"Exportar", L"Exporteren", L"Eksport", L"Dışa aktar"));
	m_btnHelp.SetWindowText(LL14(L"ヘルプ", L"Help", L"Aide", L"Guida", L"Ayuda",
		L"도움말", L"帮助", L"مساعدة", L"Справка", L"Hilfe", L"Ajuda", L"Help", L"Pomoc", L"Yardım"));
	m_btnTempo.SetWindowText(LL14(L"テンポ", L"Tempo", L"Tempo", L"Tempo", L"Tempo",
		L"템포", L"速度", L"إيقاع", L"Темп", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"Tempo"));
	m_btnVoice.SetWindowText(LL14(L"音色", L"Voice", L"Timbre", L"Voce", L"Voz",
		L"음색", L"音色", L"طابع", L"Тембр", L"Klang", L"Voz", L"Klank", L"Głos", L"Ses"));
	m_btnPencil.SetWindowText(LL14(L"音符", L"Notes", L"Notes", L"Note", L"Notas",
		L"음표", L"音符", L"نغمات", L"Ноты", L"Noten", L"Notas", L"Noten", L"Nuty", L"Nota"));
	m_btnErase.SetWindowText(LL14(L"消しゴム", L"Erase", L"Gomme", L"Gomma", L"Borrar",
		L"지우개", L"橡皮", L"ممحاة", L"Ластик", L"Radierer", L"Borracha", L"Gum", L"Gumka", L"Silgi"));
	m_btnSel.SetWindowText(LL14(L"選択", L"Select", L"Sélection", L"Selezione", L"Seleccionar",
		L"선택", L"选择", L"تحديد", L"Выбор", L"Auswahl", L"Selecionar", L"Selecteren", L"Zaznacz", L"Seç"));
	m_btnPal.SetWindowText(LL14(L"音符", L"Notes", L"Notes", L"Note", L"Notas",
		L"음표", L"音符", L"نغمات", L"Ноты", L"Noten", L"Notas", L"Noten", L"Nuty", L"Notalar"));
	m_btnPropUpd.SetWindowText(LL14(L"更新", L"Update", L"MAJ", L"Aggiorna", L"Actualizar",
		L"업데이트", L"更新", L"تحديث", L"Обновить", L"Aktualisieren", L"Atualizar", L"Bijwerken", L"Aktualizuj", L"Güncelle"));
	m_btnMark.SetWindowText(LL14(L"位置", L"Mark", L"Repère", L"Segno", L"Marca",
		L"위치", L"位置", L"علامة", L"Метка", L"Marke", L"Marca", L"Markering", L"Znacznik", L"İşaret"));
	m_btnLoopA.SetWindowText(L"A");
	m_btnLoopB.SetWindowText(L"B");
	m_btnLoopClr.SetWindowText(LL14(L"解除", L"Clear", L"Effacer", L"Azzera", L"Borrar",
		L"해제", L"清除", L"مسح", L"Сброс", L"Löschen", L"Limpar", L"Wissen", L"Wyczyść", L"Sil"));
	m_btnShowAll.SetWindowText(LL14(L"全表示", L"All", L"Tout", L"Tutto", L"Todo",
		L"전체", L"全部", L"الكل", L"Все", L"Alle", L"Tudo", L"Alles", L"Wszystko", L"Tümü"));
	if (m_btnText.GetSafeHwnd())
		m_btnText.SetWindowText(LL14(L"テキスト", L"Text", L"Texte", L"Testo", L"Texto",
			L"텍스트", L"文本", L"نص", L"Текст", L"Text", L"Texto", L"Tekst", L"Tekst", L"Metin"));
	if (m_btnArr.GetSafeHwnd())
		m_btnArr.SetWindowText(LL14(L"アレンジ", L"Arrange", L"Arranger", L"Arrangia", L"Arreglar",
			L"어레인지", L"编曲", L"ترتيب", L"Аранжировка", L"Arrange", L"Arranjo", L"Arrangeren", L"Aranż", L"Aranje"));
	if (m_btnLayout.GetSafeHwnd())
		m_btnLayout.SetWindowText(LL14(L"譜表", L"Layout", L"Portée", L"Impaginazione", L"Diseño",
			L"보표", L"谱表", L"تخطيط", L"Партитура", L"Notation", L"Layout", L"Layout", L"Układ", L"Düzen"));
	if (m_btnRoll.GetSafeHwnd())
		m_btnRoll.SetWindowText(LL14(L"ピアノロール", L"Piano roll", L"Piano roll", L"Piano roll", L"Piano roll",
			L"피아노 롤", L"钢琴卷帘", L"رول البيانو", L"Пианоролл", L"Klavierrolle", L"Piano roll", L"Piano-roll", L"Rolka", L"Piyano rulosu"));
	if (m_stripLanes.GetSafeHwnd())
		SyncStripCombos();
	UpdateHelpBar();
}

static void FmScorePumpThunk(void* ctx)
{
	CSasamiFmScoreDlg* d = (CSasamiFmScoreDlg*)ctx;
	if (d && ::IsWindow(d->GetSafeHwnd()))
		d->PumpPreviewTick();
}

BOOL CSasamiFmScoreDlg::OnInitDialog()
{
	CCustomBlurDialogExBase::OnInitDialog();
	s_inst = this;
	ScStaffSetPreviewPump(FmScorePumpThunk, this);
	ModifyStyle(0, WS_CLIPCHILDREN);
	EnableAero(FALSE);
	::SendMessage(m_hWnd, WM_SETREDRAW, FALSE, 0);

	auto flatBtn = [](CCustomStandardButton& b) {
		if (!b.GetSafeHwnd()) return;
		b.SetAeroMode(FALSE);
		b.SetFlat(TRUE);
	};
	flatBtn(m_btnOpen); flatBtn(m_btnSave); flatBtn(m_btnPlay); flatBtn(m_btnExport);
	flatBtn(m_btnHelp); flatBtn(m_btnTempo); flatBtn(m_btnVoice); flatBtn(m_btnPencil);
	flatBtn(m_btnErase); flatBtn(m_btnSel); flatBtn(m_btnPal); flatBtn(m_btnPropUpd);
	flatBtn(m_btnMark); flatBtn(m_btnLoopA); flatBtn(m_btnLoopB); flatBtn(m_btnLoopClr);
	flatBtn(m_btnShowAll);
	if (m_btnText.GetSafeHwnd()) flatBtn(m_btnText);
	if (m_btnArr.GetSafeHwnd()) flatBtn(m_btnArr);
	if (m_btnLayout.GetSafeHwnd()) flatBtn(m_btnLayout);
	if (m_btnRoll.GetSafeHwnd()) flatBtn(m_btnRoll);
	if (m_btnPencil.GetSafeHwnd()) m_btnPencil.SetIcon(IDI_SCORE_PENCIL);
	if (m_btnErase.GetSafeHwnd()) m_btnErase.SetIcon(IDI_SCORE_ERASE);
	if (m_btnPal.GetSafeHwnd()) m_btnPal.SetIcon(IDI_SCORE_NOTE_Q);
	if (m_btnTempo.GetSafeHwnd()) m_btnTempo.SetIcon(IDI_UI_MUSIC);
	if (m_btnPlay.GetSafeHwnd()) m_btnPlay.SetIcon(IDI_CTL_PLAY);
	m_edNote.SetAeroMode(FALSE);
	m_edGt.SetAeroMode(FALSE);
	m_edVel.SetAeroMode(FALSE);
	m_ch.SetAeroMode(FALSE);
	m_status.SetAeroMode(FALSE);
	ApplyLang();
	m_ch.ResetContent();
	for (int i = 0; i < SC_FM_CH; i++) {
		wchar_t s[32];
		if (i < 3)
			_snwprintf_s(s, _TRUNCATE, L"FM%d", i + 1);
		else if (i < 6)
			_snwprintf_s(s, _TRUNCATE, L"SSG%d", i - 2);
		else if (i == 6)
			wcscpy_s(s, L"RHY");
		else
			_snwprintf_s(s, _TRUNCATE, L"FM%d", i - 3);
		m_ch.AddString(s);
	}
	for (int i = 0; i < SC_FM_MISAO; i++) {
		wchar_t s[32];
		_snwprintf_s(s, _TRUNCATE, L"Misao %d", i + 1);
		m_ch.AddString(s);
	}
	m_ch.SetCurSel(0);
	m_edVel.SetWindowText(L"100");
	m_status.SetWindowText(LL14(
		L"音符で入力。1〜7で長さ。Spaceで再生。音色はTone行。",
		L"FM score: Notes tool to enter. Voice=@neiro/@CVn/custom. Tone row shows timbre.",
		L"Partition FM: crayon. Voice=@neiro/perso. Ligne Tone = timbre.",
		L"Partitura FM: matita. Voice=@neiro/custom. Riga Tone = timbro.",
		L"Partitura FM: lápiz. Voice=@neiro/custom. Fila Tone = timbre.",
		L"FM 악보: 연필 입력. Voice=@neiro/커스텀. Tone 행에 음색.",
		L"FM谱面: 铅笔输入。Voice=@neiro/自定义。Tone行显示音色。",
		L"نوتة FM: قلم. Voice=@neiro. صف Tone للطابع.",
		L"FM-партия: карандаш. Voice=@neiro/своё. Строка Tone — тембр.",
		L"FM-Partitur: Stift. Voice=@neiro/custom. Tone-Zeile = Klang.",
		L"Partitura FM: lápis. Voice=@neiro/custom. Linha Tone = timbre.",
		L"FM-partituur: potlood. Voice=@neiro/custom. Tone-rij = klank.",
		L"Partytura FM: ołówek. Voice=@neiro/własny. Wiersz Tone = barwa.",
		L"FM parti: kalem. Voice=@neiro/özel. Tone satırı = tını."));
	if (m_stripKind0.GetSafeHwnd()) {
		m_stripKind0.SetAeroMode(FALSE);
		m_stripKind1.SetAeroMode(FALSE);
		m_stripKind2.SetAeroMode(FALSE);
		m_stripDraw.SetAeroMode(FALSE);
		m_stripLanes.SetAeroMode(FALSE);
		auto mkStripHgt = [&](CCustomComboBox& cb, int id) {
			if (!cb.GetSafeHwnd())
				cb.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
					CRect(0, 0, 44, 28), this, id);
			cb.SetAeroMode(FALSE);
		};
		mkStripHgt(m_stripHgt0, IDC_SASAMI_STRIP_HGT0);
		mkStripHgt(m_stripHgt1, IDC_SASAMI_STRIP_HGT1);
		mkStripHgt(m_stripHgt2, IDC_SASAMI_STRIP_HGT2);
		if (m_helpBar.GetSafeHwnd()) m_helpBar.SetAeroMode(FALSE);
		ScStaffLoadPartStrip(&m_ui, m_curCh);
		SyncStripCombos();
	}
	if (!m_pasteMode.GetSafeHwnd())
		m_pasteMode.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
			CRect(0, 0, 100, 28), this, IDC_SASAMI_PASTE_MODE);
	m_pasteMode.ResetContent();
	m_pasteMode.AddString(LL14(L"上書き", L"Overwrite", L"Écraser", L"Sovrascrivi", L"Sobrescribir",
		L"덮어쓰기", L"覆盖", L"استبدال", L"Замена", L"Überschreiben", L"Sobrescrever", L"Overschrijven", L"Nadpisz", L"Üzerine yaz"));
	m_pasteMode.AddString(LL14(L"挿入", L"Insert", L"Insérer", L"Inserisci", L"Insertar",
		L"삽입", L"插入", L"إدراج", L"Вставка", L"Einfügen", L"Inserir", L"Invoegen", L"Wstaw", L"Ekle"));
	m_pasteMode.SetCurSel(0);
	m_pasteMode.SetAeroMode(FALSE);
	m_ui.tool = SC_TOOL_SELECT;
	m_ui.helpTopic = SC_HELP_SELECT;
	m_ui.markerSolidTrack = m_curCh;
	m_ui.pasteInsert = 0;
	SyncMeterFromDoc();
	RefreshToneLabels();
	RefreshStrip();
	UpdateNoteCursor();
	ScStaffDrawCursorsInit(&m_drawCursors);
	SyncMidiInCombos();
	RestoreUiGeom();
	LayoutChrome();
	RefreshPartEnabled();
	UpdateHelpBar();
	::SendMessage(m_hWnd, WM_SETREDRAW, TRUE, 0);
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
	return TRUE;
}

void CSasamiFmScoreDlg::UpdateHelpBar()
{
	if (!m_helpBar.GetSafeHwnd()) return;
	wchar_t buf[512];
	ScStaffFormatHelpBar(buf, 512, &m_ui, 1, m_curCh);
	m_helpBar.SetWindowText(buf);
}

void CSasamiFmScoreDlg::SyncStripCombos()
{
	auto fillKind = [](CCustomComboBox& cb, int sel) {
		cb.ResetContent();
		for (int k = 0; k < SC_STRIP_KIND_COUNT; k++)
			cb.AddString(ScStaffStripKindNameFm(k));
		if (sel < 0 || sel >= SC_STRIP_KIND_COUNT) sel = 0;
		cb.SetCurSel(sel);
		cb.SetDroppedWidth(260);
	};
	auto fillHgt = [](CCustomComboBox& cb, int sel) {
		cb.ResetContent();
		for (int h = 0; h < SC_STRIP_HGT_COUNT; h++)
			cb.AddString(ScStaffStripHeightName(h));
		if (sel < 0 || sel >= SC_STRIP_HGT_COUNT) sel = SC_STRIP_HGT_WIDE;
		cb.SetCurSel(sel);
		cb.SetDroppedWidth(100);
	};
	fillKind(m_stripKind0, m_ui.stripKind[0]);
	fillKind(m_stripKind1, m_ui.stripKind[1]);
	fillKind(m_stripKind2, m_ui.stripKind[2]);
	fillHgt(m_stripHgt0, m_ui.stripLaneHgt[0]);
	fillHgt(m_stripHgt1, m_ui.stripLaneHgt[1]);
	fillHgt(m_stripHgt2, m_ui.stripLaneHgt[2]);
	m_stripDraw.ResetContent();
	for (int d = 0; d < SC_STRIP_DRAW_COUNT; d++)
		m_stripDraw.AddString(ScStaffStripDrawModeName(d));
	if (m_ui.stripDraw < 0 || m_ui.stripDraw >= SC_STRIP_DRAW_COUNT)
		m_ui.stripDraw = SC_STRIP_DRAW_PENCIL;
	m_stripDraw.SetCurSel(m_ui.stripDraw);
	m_stripDraw.SetDroppedWidth(160);
	m_stripLanes.ResetContent();
	for (int n = 0; n <= SC_STRIP_LANES_MAX; n++)
		m_stripLanes.AddString(ScStaffStripLanesLabel(n));
	int lanes = m_ui.stripCount;
	if (lanes < 0) lanes = 0;
	if (lanes > SC_STRIP_LANES_MAX) lanes = SC_STRIP_LANES_MAX;
	m_stripLanes.SetCurSel(lanes);
	m_stripStep.ResetContent();
	m_stripStep.AddString(L"1/4");
	m_stripStep.AddString(L"1/8");
	m_stripStep.AddString(L"1/16");
	m_stripStep.AddString(L"1/32");
	m_stripStep.AddString(L"1/64");
	ScStaffNormalizeStripStep(&m_ui);
	static const int kSteps[] = { SC_PPQN, SC_PPQN / 2, SC_PPQN / 4, SC_PPQN / 8, SC_PPQN / 16 };
	int stepSel = 1;
	for (int i = 0; i < 5; i++)
		if (m_ui.stripStepTicks == kSteps[i]) { stepSel = i; break; }
	m_stripStep.SetCurSel(stepSel);
}

void CSasamiFmScoreDlg::OnCbnStrip()
{
	int k0 = m_stripKind0.GetCurSel();
	int k1 = m_stripKind1.GetCurSel();
	int k2 = m_stripKind2.GetCurSel();
	int h0 = m_stripHgt0.GetCurSel();
	int h1 = m_stripHgt1.GetCurSel();
	int h2 = m_stripHgt2.GetCurSel();
	int draw = m_stripDraw.GetCurSel();
	int lanes = m_stripLanes.GetCurSel();
	int stepSel = m_stripStep.GetCurSel();
	if (k0 >= 0) m_ui.stripKind[0] = k0;
	if (k1 >= 0) m_ui.stripKind[1] = k1;
	if (k2 >= 0) m_ui.stripKind[2] = k2;
	if (h0 >= 0) m_ui.stripLaneHgt[0] = h0;
	if (h1 >= 0) m_ui.stripLaneHgt[1] = h1;
	if (h2 >= 0) m_ui.stripLaneHgt[2] = h2;
	if (draw >= 0) m_ui.stripDraw = draw;
	if (lanes < 0) lanes = 0;
	if (lanes > SC_STRIP_LANES_MAX) lanes = SC_STRIP_LANES_MAX;
	m_ui.stripCount = lanes;
	static const int kSteps[] = { SC_PPQN, SC_PPQN / 2, SC_PPQN / 4, SC_PPQN / 8, SC_PPQN / 16 };
	if (stepSel >= 0 && stepSel < 5)
		m_ui.stripStepTicks = kSteps[stepSel];
	ScStaffNormalizeStripStep(&m_ui);
	ScStaffSavePartStrip(&m_ui, m_curCh);
	m_ui.helpTopic = SC_HELP_STRIP;
	RefreshStrip();
	LayoutChrome();
	ScStaffInvalidateBelowCaption(this);
	UpdateHelpBar();
}

void CSasamiFmScoreDlg::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	const int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
	const int shift = (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
	if (ctrl && (nChar == 'Z' || nChar == 'z')) {
		if (ScScoreHistUndo(&m_hist, m_doc.ev, &m_doc.evCount, SC_EV_MAX)) {
			ScAutoArrangeReleaseEmptySolo(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			UpdateScrollBars();
			RefreshStrip();
			NotifyEdited();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"元に戻す", L"Undo", L"Annuler", L"Annulla", L"Deshacer", L"실행 취소", L"撤销", L"تراجع", L"Отмена", L"Rückgängig", L"Desfazer", L"Ongedaan", L"Cofnij", L"Geri al"));
		}
		return;
	}
	if (ctrl && (nChar == 'Y' || nChar == 'y')) {
		if (ScScoreHistRedo(&m_hist, m_doc.ev, &m_doc.evCount, SC_EV_MAX)) {
			ScAutoArrangeReleaseEmptySolo(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			UpdateScrollBars();
			RefreshStrip();
			NotifyEdited();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"やり直し", L"Redo", L"Rétablir", L"Ripeti", L"Rehacer", L"다시 실행", L"重做", L"إعادة", L"Повтор", L"Wiederholen", L"Refazer", L"Opnieuw", L"Ponów", L"Yinele"));
		}
		return;
	}
	if (ctrl && (nChar == VK_UP || nChar == VK_DOWN)) {
		HistPush();
		const int semis = (nChar == VK_UP) ? 1 : -1;
		if (ScTransposeFmSelected(m_doc.ev, m_doc.evCount, &m_ui, semis)) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && (nChar == VK_LEFT || nChar == VK_RIGHT)) {
		HistPush();
		const int mul = (nChar == VK_RIGHT) ? 2 : 1;
		const int div = (nChar == VK_RIGHT) ? 1 : 2;
		if (ScScaleDurSelected(m_doc.ev, m_doc.evCount, &m_ui, mul, div)) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (!ctrl && ScStaffTryDurationKey(&m_ui, nChar)) {
		m_placeRest = m_ui.placeRest;
		UpdateNoteCursor();
		UpdateHelpBar();
		wchar_t st[96];
		ScStaffFormatDurationStatus(st, 96, &m_ui);
		m_status.SetWindowText(st);
		InvalidateRect(m_gridRc, FALSE);
		return;
	}
	if (!ctrl && (nChar == VK_LEFT || nChar == VK_RIGHT || nChar == VK_UP || nChar == VK_DOWN)) {
		const int px = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
		if (nChar == VK_LEFT) m_ui.scrollX -= px;
		else if (nChar == VK_RIGHT) m_ui.scrollX += px;
		else if (nChar == VK_UP) m_ui.scrollY -= 48;
		else m_ui.scrollY += 48;
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (!ctrl && (nChar == 'Q' || nChar == 'q')) {
		HistPush();
		const int n = ScQuantizeNotes(m_doc.ev, m_doc.evCount, &m_ui, m_curCh,
			ScStaffPlaceQuant(&m_ui), 100, shift);
		if (n) {
			RefreshStrip();
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		m_status.SetWindowText(ScQuantizeStatusText(shift, n));
		return;
	}
	if (nChar == VK_HOME && !ctrl) {
		m_ui.markerTick = 0;
		m_status.SetWindowText(LL14(L"マーカー→0 (Home)。Space で先頭から再生。", L"Marker → 0 (Home). Space plays from start.", L"Marqueur → 0 (Home). Espace lit depuis le début.", L"Marcatore → 0 (Home). Spazio riproduce dall’inizio.", L"Marcador → 0 (Home). Espacio reproduce desde el inicio.", L"마커→0 (Home). Space로 처음부터 재생.", L"标记→0 (Home)。Space 从开头播放。", L"علامة → 0 (Home). Space للتشغيل من البداية.", L"Маркер → 0 (Home). Space — воспроизведение с начала.", L"Markierung → 0 (Pos1). Leertaste spielt vom Anfang.", L"Marcador → 0 (Home). Espaço toca do início.", L"Markering → 0 (Home). Spatie speelt vanaf start.", L"Znacznik → 0 (Home). Spacja odtwarza od początku.", L"İşaret → 0 (Home). Space baştan çalar."));
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if ((GetKeyState(VK_SHIFT) & 0x8000) && nChar == VK_SPACE) {
		/* その場再生の特別ルート: 選択範囲(無ければ現在小節)を全パートで即試聴。 */
		if (m_ui.previewActive) {
			AutoArrangeStop();
		} else {
			PreviewRangeInstant();
		}
		return;
	}
	if (nChar == VK_SPACE) {
		if (m_ui.previewActive || ScStaffPreviewIsRunning()) {
			AutoArrangeStop();
			m_status.SetWindowText(LL14(L"停止。マーカー位置は維持 — 再生確認か Space で再開。", L"Stopped. Marker stays — Preview or Space to resume.", L"Arrêté. Le marqueur reste.", L"Fermato. Il marcatore resta.", L"Detenido. El marcador permanece.", L"정지. 마커 유지.", L"已停止。标记保留。", L"توقف. العلامة تبقى.", L"Стоп. Маркер сохранён.", L"Gestoppt. Markierung bleibt.", L"Parado. Marcador permanece.", L"Gestopt. Markering blijft.", L"Zatrzymano. Znacznik zostaje.", L"Durdu. İşaret kalır."));
		} else {
			OnBnClickedPlay();
		}
		return;
	}
	if (nChar == VK_DELETE || nChar == VK_BACK) {
		HistPush();
		if (ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui)) {
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && (nChar == 'A' || nChar == 'a')) {
		ScStaffSelClear(&m_ui);
		for (int i = 0; i < m_doc.evCount; i++) {
			uint8_t k = m_doc.ev[i].kind;
			if (k == SC_EV_FM_NOTE || k == SC_EV_FM_REST || k == SC_EV_TIE)
				ScStaffSelAdd(&m_ui, i);
		}
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (ctrl && (nChar == 'C' || nChar == 'c')) {
		m_clipN = ScStaffSelCopyEx(m_doc.ev, m_doc.evCount, &m_ui, 1, m_clip, SC_CLIP_MAX, &m_clipBase, &m_clipSpan);
		return;
	}
	if (ctrl && (nChar == 'X' || nChar == 'x')) {
		HistPush();
		m_clipN = ScStaffSelCopyEx(m_doc.ev, m_doc.evCount, &m_ui, 1, m_clip, SC_CLIP_MAX, &m_clipBase, &m_clipSpan);
		if (m_clipN > 0 && ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui)) {
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && shift && (nChar == 'V' || nChar == 'v')) {
		if (m_clipN > 0) {
			HistPush();
			ScStaffSelPasteEx(m_doc.ev, &m_doc.evCount, SC_EV_MAX, &m_ui, 1, m_clip, m_clipN, m_ui.markerTick, m_clipSpan, 1);
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && (nChar == 'V' || nChar == 'v')) {
		if (m_clipN > 0) {
			HistPush();
			int insert = m_ui.pasteInsert;
			if (GetKeyState(VK_SHIFT) & 0x8000) insert = 1;
			ScStaffSelPasteEx(m_doc.ev, &m_doc.evCount, SC_EV_MAX, &m_ui, 1, m_clip, m_clipN, m_ui.markerTick, m_clipSpan, insert);
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && (nChar == 'T' || nChar == 't')) {
		if (ScStaffTieSelected(m_doc.ev, m_doc.evCount, &m_ui))
			InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (ctrl && shift && (nChar == 'I' || nChar == 'i')) {
		if (m_ui.selRangeValid || m_ui.nSel > 0 || m_ui.selEv >= 0) {
			HistPush();
			if (ScStaffInsertBlankRange(m_doc.ev, m_doc.evCount, &m_ui)) {
				ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
				RefreshStrip();
				InvalidateRect(m_bodyRc, FALSE);
				m_status.SetWindowText(LL14(
					L"範囲に空白を挿入（後ろずらし）", L"Inserted blank (shifted later events)", L"Espace inséré", L"Inserito vuoto", L"Espacio insertado",
					L"빈 구간 삽입", L"已插入空白", L"أدرج فراغ", L"Вставлена пустота", L"Leerraum eingefügt", L"Vazio inserido", L"Leeg ingevoegd", L"Wstawiono pustkę", L"Boş eklendi"));
			}
		}
		return;
	}
	if (nChar == VK_ESCAPE) {
		ScStaffEnterSelectTool(&m_ui);
		ScStaffSelClear(&m_ui);
		UpdateNoteCursor();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	CCustomBlurDialogExBase::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CSasamiFmScoreDlg::SetupTooltips()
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
		if (HWND hChild = ::GetWindow(w.GetSafeHwnd(), GW_CHILD)) {
			if (CWnd* cw = CWnd::FromHandle(hChild))
				m_tooltip.AddTool(cw, s);
		}
	};
	tip(m_btnOpen, LL14(L"FM MML / DAT ファイル（.mml .txt .dat .f）を開きます", L"Open FM MML/DAT file (.mml .txt .dat .f)", L"Ouvrir FM MML/DAT", L"Apri FM MML/DAT", L"Abrir FM MML/DAT",
		L"FM MML/DAT 열기", L"打开 FM MML/DAT 文件", L"فتح FM MML/DAT", L"Открыть FM MML/DAT", L"FM MML/DAT öffnen", L"Abrir FM MML/DAT", L"FM MML/DAT openen", L"Otwórz FM MML/DAT", L"FM MML/DAT aç"));
	tip(m_btnSave, LL14(L"現在のFM譜面を .fpy / .fpy2 形式で保存します", L"Save FM score as .fpy / .fpy2", L"Enregistrer .fpy / .fpy2", L"Salva .fpy / .fpy2", L"Guardar .fpy / .fpy2",
		L".fpy / .fpy2로 저장", L"另存为 .fpy / .fpy2", L"حفظ .fpy / .fpy2", L"Сохранить .fpy / .fpy2", L"Speichern als .fpy / .fpy2", L"Salvar .fpy / .fpy2", L"Opslaan als .fpy / .fpy2", L"Zapisz jako .fpy / .fpy2", L".fpy / .fpy2 kaydet"));
	tip(m_btnPlay, LL14(L"赤いマーカー位置からFM音源で再生／停止します（Spaceキー）", L"Play or stop FM preview from the red marker (Space)", L"Lecture/arrêt depuis le marqueur (Espace)", L"Play/stop dal marcatore (Spazio)", L"Reproducir/detener desde marcador (Espacio)",
		L"마커부터 FM 재생/정지 (Space)", L"从红标记 FM 播放/停止（Space）", L"تشغيل/إيقاف من العلامة (Space)", L"Старт/стоп FM с маркера (Space)", L"FM-Vorschau ab Markierung (Leertaste)", L"Prévia FM do marcador (Espaço)", L"FM afspelen vanaf markering (Spatie)", L"Podgląd FM od znacznika (Spacja)", L"İşaretten FM çal (Space)"));
	tip(m_btnMark, LL14(L"マーカーツール — 上部ルーラーをクリックした位置に赤い再生開始ラインを置きます", L"Mark tool — click ruler to move the red playback start marker", L"Marqueur — clic règle", L"Marcatore — clic righello", L"Marcador — clic regla",
		L"마커 — 눈금자 클릭으로 재생 시작 위치 지정", L"标记 — 点击标尺设置红线播放起点", L"علامة — نقر المسطرة", L"Маркер — клик по линейке", L"Markierung — Klick auf Lineal", L"Marcador — clique na régua", L"Markering — klik op liniaal", L"Znacznik — klik na linijkę", L"İşaret — cetvele tıkla"));
	tip(m_btnLoopA, LL14(L"繰り返し再生の開始位置（A点）を今のマーカー位置に設定します", L"Set A-B repeat loop start (point A) at the current marker", L"Début boucle A", L"Inizio loop A", L"Inicio bucle A", L"반복 시작(A) 설정", L"设置循环起点 A", L"بداية الحلقة A", L"Начало цикла A", L"Schleifenstart A", L"Início loop A", L"Lusbegin A", L"Początek pętli A", L"Döngü A"));
	tip(m_btnLoopB, LL14(L"繰り返し再生の終了位置（B点）を今のマーカー位置に設定します", L"Set A-B repeat loop end (point B) at the current marker", L"Fin boucle B", L"Fine loop B", L"Fin bucle B", L"반복 끝(B) 설정", L"设置循环终点 B", L"نهاية الحلقة B", L"Конец цикла B", L"Schleifenende B", L"Fim loop B", L"Luseinde B", L"Koniec pętli B", L"Döngü B"));
	tip(m_btnLoopClr, LL14(L"設定した A-B 繰り返し再生区間を解除します", L"Clear A-B repeat loop range", L"Effacer boucle A-B", L"Cancella loop A-B", L"Borrar bucle A-B", L"A-B 반복 해제", L"清除 A-B 循环", L"مسح A-B", L"Сбросить A-B", L"A-B löschen", L"Limpar A-B", L"A-B wissen", L"Wyczyść A-B", L"A-B temizle"));
	tip(m_btnShowAll, LL14(L"FM / SSG / リズムの全チャンネルを譜面に表示します", L"Show all FM / SSG / Rhythm channels on the staff", L"Afficher tous les canaux FM", L"Mostra tutti i canali FM", L"Mostrar todos los canales FM", L"모든 FM/SSG/리듬 채널 표시", L"显示全部 FM/SSG/节奏声部", L"إظهار كل قنوات FM", L"Показать все каналы FM", L"Alle FM-Kanäle anzeigen", L"Mostrar todos canais FM", L"Alle FM-kanalen tonen", L"Pokaż wszystkie kanały FM", L"Tüm FM kanallarını göster"));
	tip(m_btnExport, LL14(L"このFM曲を WAV / MP3 / FLAC などの音声ファイルに書き出します", L"Render and export FM song to an audio file", L"Exporter en fichier audio", L"Esporta file audio", L"Exportar audio",
		L"FM 곡을 오디오 파일로 내보내기", L"将 FM 乐曲导出为音频文件", L"تصدير الصوت", L"Экспорт FM в аудиофайл", L"FM als Audiodatei exportieren", L"Exportar áudio FM", L"FM-audio exporteren", L"Eksport audio FM", L"FM ses dışa aktar"));
	tip(m_btnPencil, LL14(L"音符ツール — 五線譜をクリックして音符を配置します", L"Note tool — click on the staff to place notes", L"Outil note — placer des notes", L"Strumento nota", L"Herramienta nota",
		L"음표 도구 — 보표에 음표 배치", L"音符工具 — 在五线上放置音符", L"أداة النغمات", L"Инструмент нот", L"Notenwerkzeug", L"Ferramenta nota", L"Nootgereedschap", L"Narzędzie nut", L"Nota aracı"));
	tip(m_btnErase, LL14(L"消しゴムツール — クリックまたはドラッグで音符を削除します", L"Eraser — click/drag to delete notes", L"Gomme — supprimer des notes", L"Gomma — cancella note", L"Borrador — borrar notas",
		L"지우개 — 클릭/드래그로 삭제", L"橡皮 — 点击/拖动删除音符", L"ممحاة — حذف النغمات", L"Ластик — удаление нот", L"Radierer — Noten löschen", L"Borracha — apagar notas", L"Gum — noten wissen", L"Gumka — usuwaj nuty", L"Silgi — notaları sil"));
	tip(m_btnSel, LL14(L"選択ツール — 音符やマークを選択・移動・コピーします（Deleteで削除）", L"Select tool — click/drag to select or move notes/marks (Delete removes)", L"Sélection — cliquer/glisser, Suppr", L"Selezione — clic/trascina, Canc", L"Seleccionar — clic/arrastrar, Supr",
		L"선택 도구 — 음표/마크 선택 및 이동 (Delete 삭제)", L"选择工具 — 选中或移动音符/标记（Delete删除）", L"تحديد — نقر/سحب؛ Delete", L"Выбор — выделение и перемещение", L"Auswahl — markieren/verschieben", L"Selecionar — clicar/mover", L"Selecteren — klik/sleep", L"Zaznaczanie — wybieraj/przesuwaj", L"Seçim — notaları seç/taşı"));
	tip(m_btnTempo, LL14(L"テンポ設定 — 赤いマーカー位置から曲の速さ（BPM）を設定します", L"Tempo — change BPM from the red marker onward", L"Tempo — modifier BPM", L"Tempo — cambia BPM", L"Tempo — cambiar BPM",
		L"템포 — 마커 위치부터 BPM 변경", L"速度 — 从红标记起修改 BPM", L"إيقاع — تغيير BPM", L"Темп — задать BPM от маркера", L"Tempo — BPM ab Markierung", L"Tempo — alterar BPM", L"Tempo — BPM instellen", L"Tempo — ustaw BPM", L"Tempo — BPM ayarla"));
	tip(m_btnPal, LL14(L"音符パレット（全音符〜32分音符・連符・記号）", L"Note duration palette", L"Palette de durées", L"Tavolozza durate", L"Paleta de duraciones", L"음가 팔레트", L"时值调色板", L"لوحة المدد", L"Палитра длительностей", L"Notenwerte-Palette", L"Paleta de durações", L"Duurpalet", L"Paleta wartości", L"Süre paleti"));
	tip(m_btnVoice, LL14(L"FM音色エディタを開きます（4オペレータ25バイト音色を作成・試聴・パート適用）", L"Open FM Voice Editor — edit 25-byte OPNA parameters, audition, and apply to part", L"Éditeur timbre FM (25 octets)", L"Editor voce FM (25 byte)", L"Editor de voz FM (25 bytes)",
		L"FM 음색 편집기 (25바이트 파라미터·시청·적용)", L"打开 FM 音色编辑器（25字节参数编辑/试听/应用）", L"محرر صوت FM", L"Редактор тембра FM (25 байт)", L"FM-Stimmen-Editor (25 Byte)", L"Editor de voz FM", L"FM-stem-editor", L"Edytor barwy FM", L"FM ses düzenleyici"));
	tip(m_btnText, LL14(L"テキスト作曲ウィンドウ（FM / OPNA MMLエディタ）を開きます", L"Open Text Composer (FM/OPNA MML editor)", L"Ouvrir compositeur texte FM", L"Apri compositore testo FM", L"Abrir compositor de texto FM",
		L"FM 텍스트 작곡 창(MML) 열기", L"打开 FM 文本作曲窗口（OPNA MML）", L"فتح مؤلف النص FM", L"Открыть текстовый композер FM", L"FM-Textkomponist öffnen", L"Abrir compositor FM", L"FM-tekstcomponist openen", L"Otwórz edytor MML FM", L"FM metin besteciyi aç"));
	tip(m_btnHelp, LL14(L"初心者向けFM操作ガイド・MMLコマンド説明を開きます", L"Open FM score guide and MML command reference", L"Aide FM et commandes MML", L"Guida FM e comandi", L"Ayuda FM y comandos",
		L"FM 조작 가이드·MML 명령 설명", L"打开 FM 操作指南与命令说明", L"دليل FM والأوامر", L"Справка по FM и командам MML", L"FM-Hilfe & MML-Befehle", L"Ajuda FM e comandos", L"FM-hulp & commando's", L"Pomoc FM i komendy", L"FM yardım ve komutlar"));
	tip(m_btnArr, LL14(L"アレンジ／和音／パターンメニュー — ヒューマナイズ等の表情付けやコード展開を行います", L"Arrange / Chord / Pattern menu — humanize, groove, chord expansion", L"Menu Arrange / Accords / Motifs", L"Menu Arrange / Accordi / Pattern", L"Menú Arrange / Acordes / Patrones",
		L"어레인지/화음/패턴 메뉴", L"编曲/和弦/节奏型菜单", L"قائمة الترتيب والأوتار", L"Меню аранжировки/аккордов/паттернов", L"Arrange-/Akkord-/Mustermenü", L"Menu Arranjo/Acordes", L"Arrange/akkoord/patroon", L"Menu aranżacji i akordów", L"Arrange/akor/desen menüsü"));
	tip(m_btnLayout, LL14(L"譜表パレット — 拍子・調号・移調を設定します", L"Layout palette — set meter, key signature, and transpose", L"Palette portée — mesure, armure", L"Impaginazione — misura, tonalità", L"Diseño — compás, armadura",
		L"보표 팔레트 — 박자·조표·이조", L"谱表设置 — 拍号、调号与移调", L"تخطيط — إيقاع ونقل", L"Партитура — размер, тональность", L"Notation — Takt, Tonart", L"Layout — compasso, armadura", L"Layout — maat, toonsoort", L"Układ — metrum, tonacja", L"Düzen — ölçü, armatür"));
	tip(m_btnRoll, LL14(L"ピアノロールを開きます（音の長さと高さを棒グラフで編集）", L"Open Piano Roll editor (split + floating window)", L"Ouvrir le Piano Roll", L"Apri Piano Roll", L"Abrir Piano Roll",
		L"피아노 롤 열기", L"打开钢琴卷帘编辑器", L"فتح رول البيانو", L"Открыть Пианоролл", L"Klavierrolle öffnen", L"Abrir Piano Roll", L"Piano-roll openen", L"Otwórz Piano Roll", L"Piyano rulosunu aç"));
	tip(m_midiInDev, LL14(L"外付け MIDI キーボード入力デバイスを選びます", L"External MIDI keyboard input device", L"Périphérique MIDI In", L"Dispositivo MIDI In", L"Dispositivo MIDI In",
		L"MIDI 건반 입력 장치", L"选择外接 MIDI 键盘", L"جهاز MIDI In", L"Устройство MIDI In", L"MIDI-In-Gerät", L"Dispositivo MIDI In", L"MIDI-In-apparaat", L"Urządzenie MIDI In", L"MIDI In cihazı"));
	tip(m_midiInMode, LL14(L"MIDI 入力モード: OFF / Step(1音ずつ) / Realtime(演奏録音)", L"MIDI input mode: OFF / Step / Realtime", L"Mode MIDI: OFF / Pas / Temps réel", L"Modalità MIDI", L"Modo MIDI",
		L"MIDI 입력 모드 (OFF/스텝/실시간)", L"MIDI 输入模式（关/步进/实时）", L"وضع MIDI In", L"Режим MIDI (OFF/Шаг/Реалтайм)", L"MIDI-Modus (AUS/Schritt/Echtzeit)", L"Modo MIDI", L"MIDI-modus", L"Tryb MIDI", L"MIDI modu"));
	tip(m_ch, LL14(L"編集対象パート（FM1〜6 / SSG1〜3 / リズム / Misao）を切り替えます", L"Select active FM / SSG / Rhythm / Misao part to edit", L"Partie FM/SSG/RHY cible", L"Parte FM/SSG/RHY", L"Parte FM/SSG/RHY",
		L"편집 파트 선택 (FM/SSG/RHY)", L"切换当前编辑声部（FM/SSG/RHY）", L"الجزء المستهدف", L"Целевая партия FM/SSG/RHY", L"Zielpart (FM/SSG/RHY)", L"Parte FM/SSG/RHY", L"Doelpartij FM/SSG/RHY", L"Partia edycji FM/SSG/RHY", L"FM/SSG/RHY partisi"));
	tip(m_edNote, LL14(L"選択音符のMIDIノート番号（60 = 中央ド C4）", L"Selected note pitch number (60 = C4)", L"Note MIDI (60=C4)", L"Nota MIDI (60=C4)", L"Nota MIDI (60=C4)", L"음높이 번호 (60=C4)", L"音高编号（60=C4）", L"رقم النغمة", L"Номер ноты (60=C4)", L"Notennummer (60=C4)", L"Nota (60=C4)", L"Noot (60=C4)", L"Nuta (60=C4)", L"Nota (60=C4)"));
	tip(m_edGt, LL14(L"選択音符のゲート（音の伸び %）", L"Selected note gate %", L"Gate %", L"Gate %", L"Gate %", L"게이트 %", L"音长比例 %", L"البوابة %", L"Длина %", L"Gate %", L"Gate %", L"Gate %", L"Gate %", L"Gate %"));
	tip(m_edVel, LL14(L"選択音符の音量（FMボリューム値）", L"Selected note velocity / volume", L"Vélocité / Volume", L"Velocity / Volume", L"Velocidad / Volumen", L"음량/벨로시티", L"力度/音量", L"السرعة", L"Громкость", L"Lautstärke", L"Volume", L"Volume", L"Głośność", L"Ses"));
	tip(m_btnPropUpd, LL14(L"入力した音高・ゲート・音量を現在選択中の音符へ適用します", L"Apply Note / Gate / Vol values to selected note(s)", L"Appliquer aux notes", L"Applica alle note", L"Aplicar a notas", L"선택 음표에 적용", L"应用到选中音符", L"تطبيق على المحدد", L"Применить к нотам", L"Auf Noten anwenden", L"Aplicar", L"Toepassen", L"Zastosuj", L"Uygula"));
	tip(m_stripKind0, LL14(L"CC/パラメータレーン1の種類（Exp / Vol(TL) / Pitch / Gate% / Pan）", L"Lane 1 kind: Exp / Vol(TL) / Pitch / Gate% / Pan", L"Type piste 1", L"Tipo corsia 1", L"Tipo pista 1", L"레인 1 종류", L"车道 1 类型", L"نوع الممر 1", L"Тип дорожки 1", L"Spur 1 Typ", L"Tipo faixa 1", L"Baan 1 soort", L"Typ toru 1", L"Şerit 1 türü"));
	tip(m_stripKind1, LL14(L"CC/パラメータレーン2の種類", L"Lane 2 kind", L"Type piste 2", L"Tipo corsia 2", L"Tipo pista 2", L"레인 2 종류", L"车道 2 类型", L"نوع الممر 2", L"Тип дорожки 2", L"Spur 2 Typ", L"Tipo faixa 2", L"Baan 2 soort", L"Typ toru 2", L"Şerit 2 türü"));
	tip(m_stripKind2, LL14(L"CC/パラメータレーン3の種類", L"Lane 3 kind", L"Type piste 3", L"Tipo corsia 3", L"Tipo pista 3", L"레인 3 종류", L"车道 3 类型", L"نوع الممر 3", L"Тип дорожки 3", L"Spur 3 Typ", L"Tipo faixa 3", L"Baan 3 soort", L"Typ toru 3", L"Şerit 3 türü"));
	tip(m_stripHgt0, LL14(L"レーン1の縦の高さ（小 / 中 / 大）", L"Lane 1 height", L"Hauteur piste 1", L"Altezza corsia 1", L"Altura pista 1", L"레인 1 높이", L"车道 1 高度", L"ارتفاع 1", L"Высота 1", L"Höhe 1", L"Altura 1", L"Hoogte 1", L"Wysokość 1", L"Yükseklik 1"));
	tip(m_stripHgt1, LL14(L"レーン2の縦の高さ（小 / 中 / 大）", L"Lane 2 height", L"Hauteur piste 2", L"Altezza corsia 2", L"Altura pista 2", L"레인 2 높이", L"车道 2 高度", L"ارتفاع 2", L"Высота 2", L"Höhe 2", L"Altura 2", L"Hoogte 2", L"Wysokość 2", L"Yükseklik 2"));
	tip(m_stripHgt2, LL14(L"レーン3の縦の高さ（小 / 中 / 大）", L"Lane 3 height", L"Hauteur piste 3", L"Altezza corsia 3", L"Altura pista 3", L"레인 3 높이", L"车道 3 高度", L"ارتفاع 3", L"Высота 3", L"Höhe 3", L"Altura 3", L"Hoogte 3", L"Wysokość 3", L"Yükseklik 3"));
	tip(m_stripDraw, LL14(L"レーン描画モード: 鉛筆 / 直線 / 曲線", L"Strip draw mode: Pencil / Line / Curve", L"Dessin strip: Crayon / Ligne / Courbe", L"Disegno strip", L"Dibujo strip", L"스트립 그리기 방식", L"条带绘制方式", L"رسم الشريط", L"Режим рисования", L"Strip-Zeichenmodus", L"Desenho faixa", L"Strooktekenen", L"Tryb rysowania", L"Şerit çizimi"));
	tip(m_stripLanes, LL14(L"五線譜の下に表示するパラメータレーンの数（なし / ×1 / ×2 / ×3）", L"Number of parameter lanes below the staff (0–3)", L"Nombre de pistes (0–3)", L"Numero corsie (0–3)", L"Número de pistas (0–3)", L"파라미터 레인 수", L"参数车道数", L"عدد الممرات", L"Число дорожек", L"Anzahl Spuren", L"Número de faixas", L"Aantal banen", L"Liczba torów", L"Şerit sayısı"));
	tip(m_stripStep, LL14(L"パラメータレーンを描くときの横解像度（4分〜64分音符）", L"Strip horizontal resolution (1/4–1/64)", L"Résolution (1/4–1/64)", L"Risoluzione (1/4–1/64)", L"Resolución (1/4–1/64)", L"가로 해상도 (1/4~1/64)", L"横向分辨率（1/4~1/64）", L"الدقة الأفقية", L"Разрешение (1/4–1/64)", L"Auflösung (1/4–1/64)", L"Resolução", L"Resolutie", L"Rozdzielczość", L"Çözünürlük"));
	tip(m_status, LL14(L"操作結果やヒントを表示します（Space=再生/停止 · ルーラークリックで再生位置移動）", L"Status & tips (Space=play/stop · click ruler to move marker)", L"État et astuces", L"Stato e suggerimenti", L"Estado y consejos", L"상태 및 조작 힌트", L"状态与操作提示", L"الحالة والتلميحات", L"Состояние и подсказки", L"Status & Hinweise", L"Estado e dicas", L"Status & tips", L"Status i wskazówki", L"Durum ve ipuçları"));
	tip(m_pasteMode, LL14(L"貼り付け方式: 上書き / 挿入（Ctrl+Shift+V は常に挿入）", L"Paste mode: Overwrite / Insert (Ctrl+Shift+V always inserts)", L"Coller: écraser / insérer", L"Incolla: sovrascrivi / inserisci", L"Pegar: sobrescribir / insertar",
		L"붙여넣기: 덮어쓰기/삽입", L"粘贴：覆盖/插入", L"لصق: استبدال/إدراج", L"Вставка: замена/вставка", L"Einfügen: überschreiben/einfügen", L"Colar: sobrescrever/inserir", L"Plakken: overschrijven/invoegen", L"Wklej: nadpisz/wstaw", L"Yapıştır: üzerine yaz/ekle"));
	CCustomControlUtility::FinalizeDialogToolTip(m_tooltip, 460, 15000);
}

LRESULT CSasamiFmScoreDlg::OnDeferredSession(WPARAM, LPARAM)
{
	m_status.SetWindowText(LL14(L"前回のセッションを読み込んでいます…", L"Loading the last session…",
		L"Chargement de la session…", L"Caricamento sessione…", L"Cargando la sesión…",
		L"마지막 세션 읽는 중…", L"正在读取上次会话…", L"جارٍ تحميل الجلسة…", L"Загрузка сессии…",
		L"Letzte Sitzung wird geladen…", L"A carregar a sessão…", L"Laatste sessie laden…",
		L"Wczytywanie sesji…", L"Son oturum yükleniyor…"));
	PullDocFromText(1);
	if (m_doc.evCount <= 0) {
		ScFmDoc* tmp = (ScFmDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScFmDoc));
		if (tmp) {
			if (ScSessionLoadLastFm(tmp, NULL, 0))
				LoadFromDoc(*tmp);
			ScFmDocClear(tmp);
			HeapFree(GetProcessHeap(), 0, tmp);
		}
	}
	SyncMeterFromDoc();
	RefreshToneLabels();
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
	PostMessage(WM_APP + 61, 0, 0);
	return 0;
}

LRESULT CSasamiFmScoreDlg::OnDeferredInit(WPARAM, LPARAM)
{
	SetupTooltips();
	SetTimer(9125, 50, NULL);
	return 0;
}

BOOL CSasamiFmScoreDlg::PreTranslateMessage(MSG* pMsg)
{
	if (m_tooltip.GetSafeHwnd())
		m_tooltip.RelayEvent(pMsg);
	if (pMsg->message == WM_KEYDOWN) {
		const int ctrlNow = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
		const int arrow = (pMsg->wParam == VK_UP || pMsg->wParam == VK_DOWN
			|| pMsg->wParam == VK_LEFT || pMsg->wParam == VK_RIGHT);
		if (pMsg->wParam == VK_SPACE || pMsg->wParam == VK_HOME
			|| (!ctrlNow && (pMsg->wParam == 'Q' || pMsg->wParam == 'q'))
			|| (ctrlNow && arrow)
			|| ScStaffWantsScoreKey((UINT)pMsg->wParam, ctrlNow)) {
			CWnd* f = GetFocus();
			wchar_t cls[16] = {};
			if (f) ::GetClassNameW(f->GetSafeHwnd(), cls, 16);
			const BOOL inEdit = (_wcsicmp(cls, L"Edit") == 0 || _wcsicmp(cls, L"ComboBox") == 0
				|| _wcsnicmp(cls, L"RichEdit", 8) == 0);
			if (!inEdit) {
				OnKeyDown((UINT)pMsg->wParam, 1, 0);
				return TRUE;
			}
		}
		const int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
		const int shift = (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
		if (pMsg->wParam == VK_DELETE || pMsg->wParam == VK_BACK || pMsg->wParam == VK_ESCAPE ||
			(ctrl && (pMsg->wParam == 'Z' || pMsg->wParam == 'z' || pMsg->wParam == 'Y' || pMsg->wParam == 'y' ||
				pMsg->wParam == 'C' || pMsg->wParam == 'c' || pMsg->wParam == 'V' || pMsg->wParam == 'v' ||
				pMsg->wParam == 'X' || pMsg->wParam == 'x' || pMsg->wParam == 'A' || pMsg->wParam == 'a' ||
				pMsg->wParam == 'T' || pMsg->wParam == 't' || pMsg->wParam == 'I' || pMsg->wParam == 'i')) ||
			(ctrl && shift && (pMsg->wParam == 'V' || pMsg->wParam == 'v' ||
				pMsg->wParam == 'I' || pMsg->wParam == 'i'))) {
			OnKeyDown((UINT)pMsg->wParam, 1, 0);
			return TRUE;
		}
	}
	return CCustomBlurDialogExBase::PreTranslateMessage(pMsg);
}

void CSasamiFmScoreDlg::OnCbnPasteMode()
{
	m_ui.pasteInsert = (m_pasteMode.GetCurSel() == 1) ? 1 : 0;
}

void CSasamiFmScoreDlg::LayoutChrome()
{
	if (!::IsWindow(m_hWnd) || m_bInLayout) return;
	m_bInLayout = TRUE;
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	const int pad = 8, btnH = 28, cbH = 32;
	const int sbW = ScStaffScrollGutterW();
	const int sbH = ScStaffScrollGutterH();
	auto layoutCombo = [&](CCustomComboBox& c, int x, int y, int w, int h, int dropW = 0) {
		if (!c.GetSafeHwnd()) return;
		c.ModifyStyle(0, WS_CLIPSIBLINGS);
		const int visH = (h > 28) ? 28 : (h < 22 ? 22 : h);
		c.MoveWindow(x, y, w, visH);
		const int closedH = (visH - 4 > 18) ? (visH - 4) : 18;
		c.SetItemHeight(-1, closedH);
		c.SetItemHeight(0, 20);
		if (dropW > 0) c.SetDroppedWidth(dropW);
	};
	int y = cap + pad;
	int x = pad;
	const int right = rc.right - pad;
	auto place = [&](CWnd& w, int minW) {
		if (!w.GetSafeHwnd() || !(w.GetStyle() & WS_VISIBLE)) return;
		const int ww = ScChromeButtonWidth(&w, minW, 168);
		if (x > pad && x + ww > right) { y += btnH + 4; x = pad; }
		w.MoveWindow(x, y, ww, btnH);
		x += ww + 4;
	};
	auto groupGap = [&]() { x += 10; };

	/* 1行目: ファイル ｜ 再生・ループ ｜ アレンジ・譜表・ビュー・書き出し ｜ ヘルプ */
	place(m_btnOpen, 56);
	place(m_btnSave, 56);
	groupGap();
	place(m_btnPlay, 84);
	groupGap();
	place(m_btnMark, 48);
	place(m_btnLoopA, 26);
	place(m_btnLoopB, 26);
	place(m_btnLoopClr, 48);
	groupGap();
	place(m_btnArr, 68);
	if (m_btnLayout.GetSafeHwnd()) m_btnLayout.ShowWindow(SW_SHOW);
	place(m_btnLayout, 56);
	place(m_btnRoll, 88);
	place(m_btnText, 64);
	place(m_btnShowAll, 52);
	place(m_btnExport, 68);
	groupGap();
	place(m_btnHelp, 52);
	y += btnH + 6;
	x = pad;

	/* 2行目: 入力ツール（標準DAW順: 選択→音符→消去） ｜ テンポ・FM音色 ｜ パート ｜ 選択音プロパティ */
	if (m_btnPal.GetSafeHwnd()) m_btnPal.ShowWindow(SW_HIDE);
	place(m_btnSel, 56);
	place(m_btnPencil, 56);
	place(m_btnErase, 64);
	place(m_btnTempo, 56);
	place(m_btnVoice, 64);
	groupGap();
	if (m_ch.GetSafeHwnd()) {
		if (x > pad && x + 114 > right) { y += btnH + 4; x = pad; }
		layoutCombo(m_ch, x, y, 114, btnH + 4, 150);
		x += 120;
	}
	groupGap();
	const int propY = y + 3;
	const int labW = 42;
	const int edW = 48;
	auto field = [&](CWnd& ed) {
		if (!ed.GetSafeHwnd()) return;
		if (x > pad && x + labW + edW + 6 > right) { y += btnH + 4; x = pad; }
		ed.MoveWindow(x + labW, y + 3, edW, 22);
		x += labW + edW + 6;
	};
	(void)propY;
	field(m_edNote);
	field(m_edGt);
	field(m_edVel);
	place(m_btnPropUpd, 52);
	y += btnH + 6;
	x = pad;

	/* 3行目: パラメータレーン設定・貼付 ｜ MIDI In */
	layoutCombo(m_stripLanes, x, y, 114, cbH, 140); x += 120;
	layoutCombo(m_stripStep, x, y, 82, cbH, 120); x += 88;
	layoutCombo(m_stripDraw, x, y, 102, cbH, 140); x += 108;
	layoutCombo(m_pasteMode, x, y, 92, cbH, 120); x += 98;
	groupGap();
	if (x > pad && x + 168 > right) { y += cbH + 4; x = pad; }
	layoutCombo(m_midiInDev, x, y, 168, cbH); x += 174;
	if (x > pad && x + 110 > right) { y += cbH + 4; x = pad; }
	layoutCombo(m_midiInMode, x, y, 110, cbH);
	y += cbH + 6;
	if (m_ui.stripCount >= 1) {
		x = pad;
		const int avail = max(480, rc.Width() - pad * 2);
		const int hgtW = 88;
		const int kindW = min(260, max(200, (avail - hgtW * 3 - 24) / 3));
		layoutCombo(m_stripKind0, x, y, kindW, cbH, kindW + 64); x += kindW + 4;
		layoutCombo(m_stripHgt0, x, y, hgtW, cbH, 100); x += hgtW + 4;
		layoutCombo(m_stripKind1, x, y, kindW, cbH, kindW + 64); x += kindW + 4;
		layoutCombo(m_stripHgt1, x, y, hgtW, cbH, 100); x += hgtW + 4;
		layoutCombo(m_stripKind2, x, y, kindW, cbH, kindW + 64); x += kindW + 4;
		layoutCombo(m_stripHgt2, x, y, hgtW, cbH, 100);
		if (m_stripKind0.GetSafeHwnd()) m_stripKind0.ShowWindow(SW_SHOW);
		if (m_stripHgt0.GetSafeHwnd()) m_stripHgt0.ShowWindow(SW_SHOW);
		if (m_stripKind1.GetSafeHwnd())
			m_stripKind1.ShowWindow(m_ui.stripCount >= 2 ? SW_SHOW : SW_HIDE);
		if (m_stripHgt1.GetSafeHwnd())
			m_stripHgt1.ShowWindow(m_ui.stripCount >= 2 ? SW_SHOW : SW_HIDE);
		if (m_stripKind2.GetSafeHwnd())
			m_stripKind2.ShowWindow(m_ui.stripCount >= 3 ? SW_SHOW : SW_HIDE);
		if (m_stripHgt2.GetSafeHwnd())
			m_stripHgt2.ShowWindow(m_ui.stripCount >= 3 ? SW_SHOW : SW_HIDE);
		y += cbH + 4;
	} else {
		if (m_stripKind0.GetSafeHwnd()) m_stripKind0.ShowWindow(SW_HIDE);
		if (m_stripHgt0.GetSafeHwnd()) m_stripHgt0.ShowWindow(SW_HIDE);
		if (m_stripKind1.GetSafeHwnd()) m_stripKind1.ShowWindow(SW_HIDE);
		if (m_stripHgt1.GetSafeHwnd()) m_stripHgt1.ShowWindow(SW_HIDE);
		if (m_stripKind2.GetSafeHwnd()) m_stripKind2.ShowWindow(SW_HIDE);
		if (m_stripHgt2.GetSafeHwnd()) m_stripHgt2.ShowWindow(SW_HIDE);
	}
	if (m_status.GetSafeHwnd())
		m_status.MoveWindow(pad, y, max(200, rc.Width() - pad * 2), 20);
	y += 22;
	const int helpH = 52;
	const int rollH = m_ui.showRollSplit ? 140 : 0;
	const int bodyBotLimit = rc.Height() - pad - helpH - rollH;
	const int chromeBottom = y;
	m_bodyRc.SetRect(pad, chromeBottom, max(pad + 40, rc.Width()), max(chromeBottom + 40, bodyBotLimit));
	const int bodyBot = m_bodyRc.bottom - sbH;
	int stripH = ScStaffStripTotalH(&m_ui);
	if (stripH > 0) {
		const int minStrip = stripH;
		if (bodyBot - m_bodyRc.top - minStrip < 40)
			stripH = max(0, bodyBot - m_bodyRc.top - 40);
		else
			stripH = minStrip;
	}
	m_trackRc.SetRect(m_bodyRc.left, m_bodyRc.top, m_bodyRc.left + SC_TRACK_COL_W, max(m_bodyRc.top + 8, bodyBot - stripH));
	const int contentRight = m_bodyRc.right - sbW;
	m_gridRc.SetRect(m_trackRc.right, m_bodyRc.top, contentRight, m_trackRc.bottom);
	m_stripRc.SetRect(m_gridRc.left, m_trackRc.bottom, contentRight, bodyBot);
	if (rollH > 0)
		m_rollRc.SetRect(pad, m_bodyRc.bottom + 2, max(pad + 40, rc.Width()), m_bodyRc.bottom + rollH);
	else
		m_rollRc.SetRect(0, 0, 0, 0);
	m_ui.followViewW = max(1, m_gridRc.Width());
	if (m_helpBar.GetSafeHwnd())
		m_helpBar.MoveWindow(pad, rc.Height() - pad - helpH, max(200, rc.Width() - pad * 2), helpH);
	/* Scrollbars in dialog STYLE — no ShowScrollBar/ModifyStyle (OnSize re-entry crash). */
	UpdateScrollBars();
	m_bInLayout = FALSE;
	InvalidateRect(m_bodyRc, FALSE);
	if (m_rollRc.Width() > 0)
		InvalidateRect(m_rollRc, FALSE);
	ScStaffRepaintChrome(this, m_bodyRc.top);
	UpdateHelpBar();
}

void CSasamiFmScoreDlg::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogExBase::OnSize(nType, cx, cy);
	if (!m_bInLayout && m_btnOpen.GetSafeHwnd() && cx > 0 && cy > 0)
		LayoutChrome();
}

void CSasamiFmScoreDlg::OnActivate(UINT nState, CWnd* pWndOther, BOOL bMinimized)
{
	CCustomBlurDialogExBase::OnActivate(nState, pWndOther, bMinimized);
	if (nState != WA_INACTIVE && !bMinimized)
		CSasamiNotePaletteDlg::BindComposerNotify(this);
}

BOOL CSasamiFmScoreDlg::OnEraseBkgnd(CDC* pDC)
{
	if (!pDC) return TRUE;
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	const int saved = pDC->SaveDC();
	ScStaffExcludeChildWindows(*pDC, this);
	CRect chrome(0, cap, rc.right, (m_bodyRc.top > cap) ? m_bodyRc.top : rc.bottom);
	if (chrome.Height() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), chrome, RGB(236, 240, 238), 255);
#else
		pDC->FillSolidRect(&chrome, RGB(236, 240, 238));
#endif
	}
	CRect below(0, m_bodyRc.bottom, rc.right, rc.bottom);
	if (below.Height() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), below, RGB(236, 240, 238), 255);
#else
		pDC->FillSolidRect(&below, RGB(236, 240, 238));
#endif
	}
	if (m_ui.showRollSplit && m_rollRc.Width() > 4 && m_rollRc.Height() > 4) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), m_rollRc, RGB(32, 34, 40), 255);
#else
		pDC->FillSolidRect(&m_rollRc, RGB(32, 34, 40));
#endif
	}
	CRect side(m_bodyRc.right, m_bodyRc.top, rc.right, m_bodyRc.bottom);
	if (side.Width() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), side, RGB(236, 240, 238), 255);
#else
		pDC->FillSolidRect(&side, RGB(236, 240, 238));
#endif
	}
	pDC->RestoreDC(saved);
	return TRUE;
}

void CSasamiFmScoreDlg::UpdateScrollBars()
{
	if (!::IsWindow(m_hWnd)) return;
	const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
	int contentW = ScStaffScoreContentWidthPx(&m_ui, m_doc.ev, m_doc.evCount, m_ui.contentTicks);
	int pageW = max(1, m_gridRc.Width());
	int maxScrollX = max(0, contentW - pageW);
	if (m_ui.scrollX > maxScrollX) m_ui.scrollX = maxScrollX;
	if (m_ui.scrollX < 0) m_ui.scrollX = 0;
	SCROLLINFO si = {};
	si.cbSize = sizeof(si);
	si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
	si.nMin = 0;
	si.nMax = max(0, contentW);
	si.nPage = (UINT)pageW;
	si.nPos = m_ui.scrollX;
	SetScrollInfo(SB_HORZ, &si, TRUE);
	int contentH = ScStaffContentHeight(&m_ui);
	int pageH = max(1, m_gridRc.Height());
	int maxScrollY = max(0, contentH - pageH);
	if (m_ui.scrollY > maxScrollY) m_ui.scrollY = maxScrollY;
	if (m_ui.scrollY < 0) m_ui.scrollY = 0;
	si.nMax = max(0, contentH);
	si.nPage = (UINT)pageH;
	si.nPos = m_ui.scrollY;
	SetScrollInfo(SB_VERT, &si, TRUE);
}

void CSasamiFmScoreDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	if (m_sbDrag) return;
	SCROLLINFO si = { sizeof(si), SIF_ALL };
	GetScrollInfo(SB_HORZ, &si);
	int pos = si.nPos;
	const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
	switch (nSBCode) {
	case SB_LEFT: pos = si.nMin; break;
	case SB_RIGHT: pos = max(0, (int)si.nMax - (int)si.nPage + 1); break;
	case SB_LINELEFT: pos -= pxBeat; break;
	case SB_LINERIGHT: pos += pxBeat; break;
	case SB_PAGELEFT: pos -= (int)si.nPage; break;
	case SB_PAGERIGHT: pos += (int)si.nPage; break;
	case SB_THUMBTRACK:
	case SB_THUMBPOSITION: {
		SCROLLINFO ti = { sizeof(ti), SIF_TRACKPOS };
		GetScrollInfo(SB_HORZ, &ti);
		pos = ti.nTrackPos;
		break;
	}
	default: break;
	}
	int maxPos = max(0, (int)si.nMax - (int)si.nPage + 1);
	if (pos < si.nMin) pos = si.nMin;
	if (pos > maxPos) pos = maxPos;
	m_ui.scrollX = pos;
	si.fMask = SIF_POS;
	si.nPos = pos;
	SetScrollInfo(SB_HORZ, &si, TRUE);
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiFmScoreDlg::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	if (m_sbDrag) return;
	SCROLLINFO si = { sizeof(si), SIF_ALL };
	GetScrollInfo(SB_VERT, &si);
	int pos = si.nPos;
	const int rowH = max(8, ScStaffH(&m_ui));
	switch (nSBCode) {
	case SB_TOP: pos = si.nMin; break;
	case SB_BOTTOM: pos = max(0, (int)si.nMax - (int)si.nPage + 1); break;
	case SB_LINEUP: pos -= rowH / 2; break;
	case SB_LINEDOWN: pos += rowH / 2; break;
	case SB_PAGEUP: pos -= (int)si.nPage; break;
	case SB_PAGEDOWN: pos += (int)si.nPage; break;
	case SB_THUMBTRACK:
	case SB_THUMBPOSITION: {
		SCROLLINFO ti = { sizeof(ti), SIF_TRACKPOS };
		GetScrollInfo(SB_VERT, &ti);
		pos = ti.nTrackPos;
		break;
	}
	default: break;
	}
	int maxPos = max(0, (int)si.nMax - (int)si.nPage + 1);
	if (pos < si.nMin) pos = si.nMin;
	if (pos > maxPos) pos = maxPos;
	m_ui.scrollY = pos;
	si.fMask = SIF_POS;
	si.nPos = pos;
	SetScrollInfo(SB_VERT, &si, TRUE);
	InvalidateRect(m_bodyRc, FALSE);
}


void CSasamiFmScoreDlg::RefreshStrip()
{
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
	ScStaffEnsureStripFromDoc(&m_ui, m_doc.ev, m_doc.evCount, m_curCh);
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
}

void CSasamiFmScoreDlg::SyncPropFromSel()
{
	if (m_ui.selEv < 0 || m_ui.selEv >= m_doc.evCount) return;
	const ScEvent& e = m_doc.ev[m_ui.selEv];
	if (e.kind != SC_EV_FM_NOTE) return;
	int midi = (((e.a >> 4) & 0x0F) * 12 + (e.a & 0x0F) + 12);
	CString s;
	s.Format(L"%d", midi);
	m_edNote.SetWindowText(s);
	s.Format(L"%d", (int)e.dur);
	m_edGt.SetWindowText(s);
	s.Format(L"%d", e.b ? (int)e.b : 100);
	m_edVel.SetWindowText(s);
}

void CSasamiFmScoreDlg::OnPaint()
{
	CPaintDC dc(this);
	ScStaffCaptionPaintThenExclude(dc, m_hWnd);
	ScStaffExcludeChildWindows(dc, this);
	CRect panel = m_bodyRc;
	if (panel.Width() < 8 || panel.Height() < 8)
		return;
	const uint64_t bodyKey = ScStaffViewKey(&m_ui, m_doc.ev, m_doc.evCount,
		panel.Width(), panel.Height(), m_curCh, 1);
	HDC bodyMem = NULL;
	const int bodyHit = ScViewCacheBegin(this, 0, dc.GetSafeHdc(), panel.Width(), panel.Height(), bodyKey, &bodyMem);
	if (!bodyMem)
		return;
	if (!bodyHit) {
	CDC mem;
	mem.Attach(bodyMem);
	m_ui.paintOmitPlayhead = 1;
	mem.FillSolidRect(0, 0, panel.Width(), panel.Height(), RGB(236, 240, 238));
	CRect track = m_trackRc; track.OffsetRect(-panel.left, -panel.top);
	CRect grid = m_gridRc; grid.OffsetRect(-panel.left, -panel.top);
	CRect strip = m_stripRc; strip.OffsetRect(-panel.left, -panel.top);
	if (track.Width() > 2 && track.Height() > 2)
		ScStaffPaintTracks(mem, track, &m_ui, m_curCh, m_doc.ev, m_doc.evCount);
	if (grid.Width() > 2 && grid.Height() > 2)
		ScStaffPaintStaves(mem, grid, &m_ui, m_doc.ev, m_doc.evCount, 1, m_curCh, m_doc.tempoT);
	if (strip.Width() > 2 && strip.Height() > 2)
		ScStaffPaintStrip(mem, strip, &m_ui);
	if (m_ui.marqueeOn) {
		m_ui.marqueeX0 -= panel.left; m_ui.marqueeX1 -= panel.left;
		m_ui.marqueeY0 -= panel.top; m_ui.marqueeY1 -= panel.top;
		ScStaffPaintMarquee(mem, &m_ui);
		m_ui.marqueeX0 += panel.left; m_ui.marqueeX1 += panel.left;
		m_ui.marqueeY0 += panel.top; m_ui.marqueeY1 += panel.top;
	}
	mem.SetBkMode(TRANSPARENT);
	mem.SetTextColor(RGB(40, 60, 50));
	CFont* oldF = mem.SelectObject(GetFont());
	mem.SelectObject(oldF);
	CRect bodyRel = m_bodyRc; bodyRel.OffsetRect(-panel.left, -panel.top);
	CRect clientRel(0, 0, panel.Width(), panel.Height());
	CRect viewRel(grid.left, grid.top, grid.right, track.bottom);
	const int sbGutter = ScStaffScrollGutterW();
	if (sbGutter > 0 && bodyRel.Width() > sbGutter)
		mem.FillSolidRect(bodyRel.right - sbGutter, bodyRel.top, sbGutter, bodyRel.Height(), RGB(236, 240, 238));
	ScStaffPaintScrollThumbs(mem, clientRel, bodyRel, viewRel, &m_ui, max(1, m_gridRc.Width()), max(1, m_gridRc.Height()),
		m_doc.ev, m_doc.evCount);
	mem.Detach();
	m_ui.paintOmitPlayhead = 0;
	ScViewCacheCommit(this, 0, bodyKey);
	}
	ScViewCacheBlit(this, 0, dc.GetSafeHdc(), panel.left, panel.top, panel.Width(), panel.Height());
	ScStaffPaintTransportBar(dc, m_gridRc, &m_ui, m_doc.ev, m_doc.evCount);
	if (m_ui.showRollSplit && m_rollRc.Width() > 8)
		ScPianoRollPaint(dc, m_rollRc, &m_rollView, m_doc.ev, m_doc.evCount, &m_ui, m_curCh);
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(RGB(40, 55, 45));
	CFont* oldLab = dc.SelectObject(GetFont());
	if (m_edNote.GetSafeHwnd()) {
		CRect er; m_edNote.GetWindowRect(&er); ScreenToClient(&er);
		{
			CRect lr(er.left - 42, er.top, er.left - 4, er.bottom);
			dc.DrawText(LL14(L"音", L"Note", L"Note", L"Nota", L"Nota", L"음", L"音", L"نغمة", L"Нота", L"Note", L"Nota", L"Noot", L"Nuta", L"Nota"), lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		}
	}
	if (m_edGt.GetSafeHwnd()) {
		CRect er; m_edGt.GetWindowRect(&er); ScreenToClient(&er);
		{
			CRect lr(er.left - 42, er.top, er.left - 4, er.bottom);
			dc.DrawText(LL14(L"長さ", L"Gate", L"Durée", L"Durata", L"Duración", L"길이", L"长度", L"مدة", L"Длина", L"Länge", L"Duração", L"Duur", L"Długość", L"Süre"), lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		}
	}
	if (m_edVel.GetSafeHwnd()) {
		CRect er; m_edVel.GetWindowRect(&er); ScreenToClient(&er);
		{
			CRect lr(er.left - 42, er.top, er.left - 4, er.bottom);
			dc.DrawText(LL14(L"音量", L"Vol", L"Vol", L"Vol", L"Vol", L"음량", L"音量", L"صوت", L"Громк.", L"Laut", L"Vol", L"Vol", L"Głośn.", L"Ses"), lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		}
	}
	dc.SelectObject(oldLab);
}

void CSasamiFmScoreDlg::PlaceOrEditAt(CPoint pt)
{
	int snapTr = -1;
	if (ScStaffSnapMarkerToToneExcClick(m_gridRc, m_trackRc, &m_ui, m_doc.ev, m_doc.evCount, pt, &snapTr)) {
		m_curCh = snapTr;
		m_ch.SetCurSel(m_curCh);
		m_ui.visible[snapTr] = 1;
	}
	if (ScStaffIsInLayoutZone(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, pt)) {
		m_status.SetWindowText(LL14(L"譜表領域 — ここに音符は置けません",
			L"Layout zone — notes cannot be placed here", L"Zone de mesure — pas de notes", L"Zona layout — no note",
			L"Zona de compás — sin notas", L"보표 영역 — 음표 불가", L"谱表区域 — 不可放置音符",
			L"منطقة التخطيط — لا نغمات", L"Зона разметки — ноты нельзя", L"Layout-Zone — keine Noten",
			L"Zona de layout — sem notas", L"Layoutzone — geen noten", L"Strefa układu — brak nut", L"Düzen alanı — nota yok"));
		return;
	}
	int ctrlTr = -1;
	int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, pt, &ctrlTr);
	int markTr = -1;
	int mark = ScStaffHitStaffMark(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, pt, &markTr);
	int hitTr = -1;
	int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, pt, &hitTr);

	if (m_ui.tool == SC_TOOL_ERASER) {
		int del = -1;
		if (ctrl >= 0) del = ctrl;
		else if (mark >= 0) del = mark;
		else if (hit >= 0) del = hit;
		if (del >= 0) {
			ScStaffSelSetPrimary(&m_ui, del);
			ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"削除しました", L"Deleted", L"Supprimé", L"Eliminato", L"Eliminado", L"삭제됨", L"已删除", L"تم الحذف", L"Удалено", L"Gelöscht", L"Apagado", L"Verwijderd", L"Usunięto", L"Silindi"));
		}
		return;
	}

	if (ctrl >= 0) {
		m_ui.selEv = ctrl;
		m_curCh = m_doc.ev[ctrl].ch;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		if (ScStaffIsStaffMarkKind(m_doc.ev[ctrl].kind, 1)) {
			ScStaffSelSetPrimary(&m_ui, ctrl);
			m_status.SetWindowText(LL14(L"マーク選択 — Delete/Backspace/消しゴムで |: :| 8va… を削除", L"Mark selected — Delete/Backspace / Eraser removes |: :| 8va…", L"Marque sélectionnée — Suppr/Gomme enlève |: :| 8va…", L"Segno selezionato — Canc/Gomma rimuove |: :| 8va…", L"Marca seleccionada — Supr/Borrar quita |: :| 8va…", L"마크 선택 — Delete/Backspace/지우개로 |: :| 8va… 삭제", L"已选标记 — Delete/Backspace/橡皮删除 |: :| 8va…", L"علامة محددة — Delete/Backspace/الممحاة تزيل |: :| 8va…", L"Знак выбран — Delete/Backspace/ластик удаляет |: :| 8va…", L"Zeichen gewählt — Entf/Radierer entfernt |: :| 8va…", L"Marca selecionada — Del/borracha remove |: :| 8va…", L"Markering geselecteerd — Del/gum verwijdert |: :| 8va…", L"Zaznaczono znak — Del/gumka usuwa |: :| 8va…", L"İşaret seçili — Del/silgi |: :| 8va… siler"));
		}
		InvalidateRect(m_gridRc, FALSE);
		return;
	}
	if (m_ui.tool == SC_TOOL_SELECT && mark >= 0) {
		if (GetKeyState(VK_SHIFT) & 0x8000)
			ScStaffSelAdd(&m_ui, mark);
		else
			ScStaffSelSetPrimary(&m_ui, mark);
		m_curCh = m_doc.ev[mark].ch;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_status.SetWindowText(LL14(L"マーク選択 — Delete/Backspace で削除", L"Mark selected — Delete/Backspace removes", L"Marque sélectionnée — Suppr/Retour arrière", L"Segno selezionato — Canc/Backspace", L"Marca seleccionada — Supr/Retroceso", L"마크 선택 — Delete/Backspace로 삭제", L"已选标记 — Delete/Backspace 删除", L"علامة محددة — Delete/Backspace للحذف", L"Знак выбран — Delete/Backspace", L"Zeichen gewählt — Entf/Rücktaste", L"Marca selecionada — Del/Backspace", L"Markering geselecteerd — Del/Backspace", L"Zaznaczono znak — Del/Backspace", L"İşaret seçili — Del/Backspace"));
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, pt, &ctrlTr))
		return;
	if (m_ui.tool == SC_TOOL_SELECT) {
		if (hit >= 0) {
			const int ch = (int)m_doc.ev[hit].ch;
			m_ui.markerSolidTrack = ch;
			m_curCh = ch;
			if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
			const int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
			if (shift) {
				if (ScStaffSelHas(&m_ui, hit)) ScStaffSelRemove(&m_ui, hit);
				else ScStaffSelAdd(&m_ui, hit);
			} else if (ScStaffSelHas(&m_ui, hit) && m_ui.nSel > 1) {
				/* keep the group so the chord can be dragged */
			} else {
				ScStaffSelClear(&m_ui);
				ScStaffSelAdd(&m_ui, hit);
			}
			m_ui.selRangeValid = 0;
			m_ui.dragEv = hit;
			m_ui.dragMode = 2;
			m_dragLastX = pt.x;
			m_dragLastY = pt.y;
			m_histDragPushed = 0;
			SyncPropFromSel();
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		} else {
			ScStaffSelClear(&m_ui);
			m_ui.marqueeOn = 1;
			m_ui.marqueeX0 = m_ui.marqueeX1 = pt.x;
			m_ui.marqueeY0 = m_ui.marqueeY1 = pt.y;
			SetCapture();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (m_ui.tool == SC_TOOL_TIE) {
		if (hit >= 0) {
			if (!ScStaffSelHas(&m_ui, hit))
				ScStaffSelAdd(&m_ui, hit);
			else
				ScStaffTieSelected(m_doc.ev, m_doc.evCount, &m_ui);
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (hit >= 0) {
		m_ui.selEv = hit;
		ScStaffSelClear(&m_ui);
		ScStaffSelAdd(&m_ui, hit);
		m_ui.dragEv = hit;
		m_ui.dragOriginX = pt.x;
		{
			const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
			int x1 = ScStaffTickToX(m_doc.ev[hit].tick + (m_doc.ev[hit].dur ? m_doc.ev[hit].dur : SC_PPQN / 4),
				m_ui.scrollX, ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount), pxBeat, &m_ui, m_doc.ev, m_doc.evCount);
			m_ui.dragMode = (pt.x >= x1 - 8) ? 1 : 2;
		}
		m_dragLastX = pt.x;
		m_dragLastY = pt.y;
		m_histDragPushed = 0;
		SyncPropFromSel();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (hit == -2 && hitTr >= 0) {
		m_curCh = hitTr;
		m_ch.SetCurSel(m_curCh);
		m_ui.visible[hitTr] = 1;
		m_ui.markerSolidTrack = hitTr;
		const int quant = ScStaffPlaceQuant(&m_ui);
		uint32_t tick = ScStaffXToTick(pt.x, m_ui.scrollX, ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount), m_ui.pxBeat, quant, &m_ui, m_doc.ev, m_doc.evCount);
		int staffTop = ScStaffVisibleLaneStaffTop(m_gridRc, &m_ui, hitTr);
		if (staffTop < 0) return;
		int written = ScStaffYToMidiNoteTrack(&m_ui, hitTr, staffTop, pt.y, tick, m_doc.ev, m_doc.evCount) + m_accidental;
		const int oct = ScStaffOttavaOctaves(m_doc.ev, m_doc.evCount, hitTr, tick);
		int note = ScStaffWrittenToSounding(written, oct);
		/* FM channels are monophonic at a tick: replace any note/rest already there */
		for (int i = m_doc.evCount - 1; i >= 0; --i) {
			const ScEvent& e = m_doc.ev[i];
			if ((int)e.ch != hitTr) continue;
			if (e.tick != tick) continue;
			if (e.kind != SC_EV_FM_NOTE && e.kind != SC_EV_FM_REST) continue;
			for (int j = i; j + 1 < m_doc.evCount; j++)
				m_doc.ev[j] = m_doc.ev[j + 1];
			m_doc.evCount--;
			if (m_ui.selEv == i) m_ui.selEv = -1;
			else if (m_ui.selEv > i) m_ui.selEv--;
		}
		HistPush();
		if (m_placeRest) {
			ScFmAddRest(&m_doc, tick, hitTr, m_ui.placeDur);
		} else if (m_ui.patternMode) {
			ScPatternPlace(m_doc.ev, &m_doc.evCount, SC_EV_MAX, hitTr,
				tick, note, 100, 100, m_ui.patternId, 1,
				m_ui.meterNumer, m_ui.meterDenom, SC_PPQN);
			for (int i = 0; i < m_doc.evCount; i++) {
				if (m_doc.ev[i].kind == SC_EV_NOTE && (int)m_doc.ev[i].ch == hitTr) {
					m_doc.ev[i].kind = SC_EV_FM_NOTE;
					m_doc.ev[i].a = MidiToFmNoteByte(m_doc.ev[i].a);
				} else if (m_doc.ev[i].kind == SC_EV_REST && (int)m_doc.ev[i].ch == hitTr) {
					m_doc.ev[i].kind = SC_EV_FM_REST;
				}
			}
			m_ui.markerTick = tick + (uint32_t)ScPatternSpanTicks(m_ui.patternId, 1,
				m_ui.meterNumer, m_ui.meterDenom, SC_PPQN);
			m_status.SetWindowText(ScPatternName(m_ui.patternId));
		} else if (m_ui.chordMode && hitTr != 6) {
			/* Poly chord on FM staff (visual/edit); hardware may still be mono. */
			ScChordPlaceAt(m_doc.ev, &m_doc.evCount, SC_EV_MAX, hitTr,
				tick, note, m_ui.placeDur, 100, 100, m_ui.chordType, m_ui.chordVoices,
				SC_EV_FM_NOTE, 1);
			m_ui.selEv = m_doc.evCount > 0 ? m_doc.evCount - 1 : -1;
			m_status.SetWindowText(ScChordTypeName(m_ui.chordType));
		} else {
			uint8_t nb;
			if (hitTr == 6) {
				int pad = (note - 36) / 2;
				if (pad < 0) pad = 0;
				if (pad > 5) pad = 5;
				nb = (uint8_t)pad;
			} else if (ScStaffIsFmSsgTrack(1, hitTr)) {
				const int oct = note / 12;
				const int sc = note % 12;
				nb = (uint8_t)(((oct & 0x0F) << 4) | (sc & 0x0F));
			} else {
				nb = MidiToFmNoteByte(note);
			}
			ScFmAddNote(&m_doc, tick, hitTr, nb, m_ui.placeDur);
			m_ui.selEv = m_doc.evCount - 1;
			m_ui.dragEv = m_ui.selEv;
			m_ui.dragOriginX = pt.x;
			SyncPropFromSel();
		}
		RefreshStrip();
		InvalidateRect(m_bodyRc, FALSE);
	}
}

void CSasamiFmScoreDlg::UpdateNoteCursor()
{
	if (m_noteCur) {
		::DestroyCursor(m_noteCur);
		m_noteCur = NULL;
	}
	if (m_ui.tool == SC_TOOL_PENCIL)
		m_noteCur = ScStaffCreateBlankCursor();
	else
		m_noteCur = NULL;
}

void CSasamiFmScoreDlg::UpdateHover(CPoint pt)
{
	m_ui.hoverValid = 0;
	if (!m_gridRc.PtInRect(pt) || m_ui.tool != SC_TOOL_PENCIL) return;
	if (pt.y < ScStaffGridBodyTop(m_gridRc.top, &m_ui)) return;
	if (ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, pt, NULL)) return;
	if (ScStaffHitPartBand(m_gridRc, &m_ui, pt, NULL, NULL, NULL, NULL)) return;
	int hitTr = -1;
	int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, pt, &hitTr);
	if (hit != -2 || hitTr < 0) {
		int yCursor = ScStaffGridBodyTop(m_gridRc.top, &m_ui) - m_ui.scrollY;
		hitTr = -1;
		hit = -1;
		for (int tr = 0; tr < m_ui.trackCount; tr++) {
			const int rowH = ScStaffRowH(&m_ui, tr);
			const int rowTop = yCursor;
			yCursor += rowH;
			if (!m_ui.visible[tr]) continue;
			const int noteTop = ScStaffRowNoteAreaTop(&m_ui, tr, rowTop);
			if (pt.y >= noteTop && pt.y < rowTop + rowH - SC_PART_GAP) {
				hit = -2;
				hitTr = tr;
				break;
			}
		}
	}
	if (hit != -2 || hitTr < 0) return;
	int staffTop = ScStaffVisibleLaneStaffTop(m_gridRc, &m_ui, hitTr);
	if (staffTop < 0) return;
	const int quant = ScStaffPlaceQuant(&m_ui);
	m_ui.hoverTick = ScStaffXToTick(pt.x, m_ui.scrollX, ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount), m_ui.pxBeat, quant, &m_ui, m_doc.ev, m_doc.evCount);
	m_ui.hoverNote = ScStaffWrittenToSounding(
		ScStaffYToMidiNoteTrack(&m_ui, hitTr, staffTop, pt.y, m_ui.hoverTick, m_doc.ev, m_doc.evCount) + m_accidental,
		ScStaffOttavaOctaves(m_doc.ev, m_doc.evCount, hitTr, m_ui.hoverTick));
	m_ui.hoverTrack = hitTr;
	m_ui.placeRest = m_placeRest;
	m_ui.hoverValid = 1;
}

void CSasamiFmScoreDlg::UpdateHoverStatus(CPoint pt)
{
	wchar_t st[256];
	if (!ScStaffFormatPointerStatus(&m_ui, m_doc.ev, m_doc.evCount, 1, m_gridRc, pt, st, 256))
		return;
	if (wcscmp(st, m_lastHoverSt) == 0) return;
	wcsncpy_s(m_lastHoverSt, st, _TRUNCATE);
	if (m_status.GetSafeHwnd())
		m_status.SetWindowText(st);
}

void CSasamiFmScoreDlg::RefreshToneLabels()
{
	for (int i = 0; i < m_ui.trackCount && i < 32; i++) {
		m_ui.vstLabel[i][0] = 0;
		m_ui.progLabel[i][0] = 0;
	}
	int voiceForTrack[32];
	int builtinNeiro[32];
	for (int i = 0; i < 32; ++i) { voiceForTrack[i] = -1; builtinNeiro[i] = -1; }
	for (int i = 0; i < m_doc.evCount; i++) {
		const ScEvent& e = m_doc.ev[i];
		if (e.kind != SC_EV_FM_VOICE || e.tick != 0) continue;
		int ch = e.ch;
		if (ch < 0 || ch >= 32) continue;
		if (e.b == 1 && e.a < m_doc.voiceCount) { voiceForTrack[ch] = e.a; builtinNeiro[ch] = -1; }
		else if (e.b == 0) { builtinNeiro[ch] = e.a; voiceForTrack[ch] = -1; }
	}
	for (int ch = 0; ch < m_ui.trackCount && ch < 32; ++ch) {
		if (ScStaffIsFmSsgTrack(1, ch) || ScStaffIsOpnaRhythmTrack(1, ch)) {
			if (ScStaffIsOpnaRhythmTrack(1, ch)) {
				wcscpy_s(m_ui.vstLabel[ch], L"RHY pads");
				wcscpy_s(m_ui.progLabel[ch], L"BD SD TOP HH TOM RIM");
			} else {
				_snwprintf_s(m_ui.vstLabel[ch], _TRUNCATE, L"SSG%d", ch - 2);
				wcscpy_s(m_ui.progLabel[ch], L"(no @neiro)");
			}
			continue;
		}
		if (ch >= SC_FM_CH && ch < SC_FM_TOTAL) {
			const int mi = ch - SC_FM_CH;
			if (m_doc.pcmRelPath[mi][0]) {
				const wchar_t* leaf = wcsrchr(m_doc.pcmRelPath[mi], L'\\');
				if (!leaf) leaf = wcsrchr(m_doc.pcmRelPath[mi], L'/');
				_snwprintf_s(m_ui.vstLabel[ch], _TRUNCATE, L"PCM %u", (unsigned)m_doc.pcmSlot[mi]);
				wcsncpy_s(m_ui.progLabel[ch], leaf ? leaf + 1 : m_doc.pcmRelPath[mi], _TRUNCATE);
			} else {
				wcscpy_s(m_ui.vstLabel[ch], L"(no sample)");
				wcscpy_s(m_ui.progLabel[ch], L"Misao MIDI synth");
			}
			continue;
		}
		if (builtinNeiro[ch] >= 0) {
			_snwprintf_s(m_ui.vstLabel[ch], _TRUNCATE, L"@%d", builtinNeiro[ch]);
			wcscpy_s(m_ui.progLabel[ch], L"neiro builtin");
		} else {
			const int vi = voiceForTrack[ch];
			if (vi >= 0 && vi < m_doc.voiceCount) {
				_snwprintf_s(m_ui.vstLabel[ch], _TRUNCATE, L"Voice#%d", vi);
				const int af = m_doc.voices[vi][24];
				_snwprintf_s(m_ui.progLabel[ch], _TRUNCATE, L"ALG %d  FB %d", af & 7, (af >> 3) & 7);
			} else {
				wcscpy_s(m_ui.vstLabel[ch], L"(no voice)");
				wcscpy_s(m_ui.progLabel[ch], L"ALG --  FB --");
			}
		}
	}
}

void CSasamiFmScoreDlg::OpenVoiceEditor()
{
	if (m_curCh >= SC_FM_CH && m_curCh < SC_FM_TOTAL) {
		const int mi = m_curCh - SC_FM_CH;
		CFileDialog dlg(TRUE, L"wav", NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
			L"PCM samples (*.wav;*.mp3;*.flac)|*.wav;*.mp3;*.flac|All files (*.*)|*.*||", this);
		if (dlg.DoModal() != IDOK) return;
		/* Preview / unsaved: keep full path (no copy). Save→fpy2 copies beside file. */
		wcsncpy_s(m_doc.pcmRelPath[mi], dlg.GetPathName(), _TRUNCATE);
		m_doc.pcmSlot[mi] = (uint8_t)mi;
		m_doc.pcmAbsUntilSave[mi] = 1;
		m_doc.needFpy2 = 1;
		const uint32_t atTick = m_ui.markerTick;
		ScFmAddPcmSample(&m_doc, atTick, m_curCh, m_doc.pcmSlot[mi]);
		ScFmAddVoiceSelect(&m_doc, atTick, m_curCh, m_doc.pcmSlot[mi], 0);
		RefreshToneLabels();
		InvalidateRect(m_trackRc, FALSE);
		CString st;
		st.Format(L"Misao PCM slot %u (full path until save): %s",
			(unsigned)m_doc.pcmSlot[mi], m_doc.pcmRelPath[mi]);
		m_status.SetWindowText(st);
		return;
	}
	uint8_t v[25];
	int vi = (m_doc.voiceCount > 0) ? 0 : -1;
	for (int i = 0; i < m_doc.evCount; ++i) {
		const ScEvent& e = m_doc.ev[i];
		if (e.kind == SC_EV_FM_VOICE && e.ch == m_curCh && e.b == 1 && e.a < m_doc.voiceCount)
			vi = e.a;
	}
	if (vi >= 0)
		memcpy(v, m_doc.voices[vi], 25);
	else {
		memset(v, 0, 25);
		v[24] = 0x3C;
	}
	CSasamiFmVoiceDlg dlg(this);
	if (dlg.DoEdit(this, v) == IDOK) {
		HistPush();
		if (vi >= 0) {
			memcpy(m_doc.voices[vi], v, 25);
		} else {
			vi = ScFmAllocVoice(&m_doc, v);
			if (vi < 0) vi = 0;
		}
		/* Bind custom voice + audible TL at marker (same-tick: voice then vol, before notes). */
		const uint32_t atTick = m_ui.markerTick;
		ScFmAddVoiceSelect(&m_doc, atTick, m_curCh, vi, 1);
		ScFmAddVolTl(&m_doc, atTick, m_curCh, 16);
		RefreshToneLabels();
		InvalidateRect(m_trackRc, FALSE);
		m_status.SetWindowText(LL14(L"音色を更新しました（カスタムバンク + 現パートの FNEIRO/FVOL）", L"Voice updated (custom bank + FNEIRO/FVOL on current part)", L"Timbre mis à jour (banque perso + FNEIRO/FVOL sur la partie courante)", L"Voce aggiornata (bank personalizzato + FNEIRO/FVOL sulla parte corrente)", L"Voz actualizada (banco personal + FNEIRO/FVOL en la parte actual)", L"음색 갱신됨 (커스텀 뱅크 + 현재 파트의 FNEIRO/FVOL)", L"音色已更新（自定义库 + 当前声部的 FNEIRO/FVOL）", L"تم تحديث الصوت (بنك مخصص + FNEIRO/FVOL للجزء الحالي)", L"Голос обновлён (свой банк + FNEIRO/FVOL на текущей партии)", L"Stimme aktualisiert (Custom-Bank + FNEIRO/FVOL der aktuellen Part)", L"Voz atualizada (banco custom + FNEIRO/FVOL na parte atual)", L"Stem bijgewerkt (custom bank + FNEIRO/FVOL op huidige partij)", L"Zaktualizowano głos (własny bank + FNEIRO/FVOL na bieżącej partii)", L"Ses güncellendi (özel bank + mevcut partide FNEIRO/FVOL)"));
	}
}

void CSasamiFmScoreDlg::OnLButtonDown(UINT nFlags, CPoint point)
{
	const int capH = CCC_GetCustomCaptionHeight(m_hWnd);
	if (capH > 0 && point.y >= 0 && point.y < capH) {
		CCustomBlurDialogExBase::OnLButtonDown(nFlags, point);
		return;
	}
	if (m_ui.showRollSplit && m_rollRc.PtInRect(point)) {
		if (ScPianoRollPtInKeys(m_rollRc, point) || ScPianoRollPtInMarkLane(m_rollRc, point)) {
			if (ScPianoRollPtInMarkLane(m_rollRc, point))
				m_ui.markerTick = ScPianoRollXToTick(&m_rollView, m_rollRc, &m_ui, point.x);
			InvalidateRect(m_rollRc, FALSE);
			return;
		}
		if (m_ui.tool == SC_TOOL_PENCIL) {
			uint32_t tick = ScPianoRollXToTick(&m_rollView, m_rollRc, &m_ui, point.x);
			tick = (tick / (uint32_t)ScStaffPlaceQuant(&m_ui)) * (uint32_t)ScStaffPlaceQuant(&m_ui);
			int note = ScPianoRollYToNote(&m_rollView, m_rollRc, point.y);
			HistPush();
			ScFmAddNote(&m_doc, tick, m_curCh, MidiToFmNoteByte(note), m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN / 4);
			m_ui.markerTick = tick;
			SyncTextIfOpen();
			InvalidateRect(m_rollRc, FALSE);
			InvalidateRect(m_bodyRc, FALSE);
			return;
		}
		if (m_ui.tool == SC_TOOL_ERASER) {
			int hit = ScPianoRollHitNote(&m_rollView, m_rollRc, m_doc.ev, m_doc.evCount, &m_ui, m_curCh, point);
			if (hit < 0) hit = ScPianoRollHitResize(&m_rollView, m_rollRc, m_doc.ev, m_doc.evCount, &m_ui, m_curCh, point);
			if (hit >= 0) {
				HistPush();
				ScStaffSelClear(&m_ui);
				ScStaffSelAdd(&m_ui, hit);
				ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui);
				InvalidateRect(m_rollRc, FALSE);
				InvalidateRect(m_bodyRc, FALSE);
			}
			return;
		}
		int hit = ScPianoRollHitNote(&m_rollView, m_rollRc, m_doc.ev, m_doc.evCount, &m_ui, m_curCh, point);
		if (hit >= 0) {
			if (!(nFlags & MK_CONTROL)) ScStaffSelClear(&m_ui);
			ScStaffSelAdd(&m_ui, hit);
			m_ui.markerTick = m_doc.ev[hit].tick;
		} else {
			m_ui.markerTick = ScPianoRollXToTick(&m_rollView, m_rollRc, &m_ui, point.x);
		}
		InvalidateRect(m_rollRc, FALSE);
		InvalidateRect(m_bodyRc, FALSE);
		RefreshBoundRoll();
		return;
	}
	CRect client; GetClientRect(&client);
	CPoint bp(point.x - m_bodyRc.left, point.y - m_bodyRc.top);
	CRect bodyRel(0, 0, m_bodyRc.Width(), m_bodyRc.Height());
	CRect viewRel(0, 0, m_gridRc.Width(), m_trackRc.bottom - m_bodyRc.top);
	int sbPos = 0;
	int sbHit = ScStaffHitScroll(bodyRel, bodyRel, viewRel, &m_ui,
		max(1, m_gridRc.Width()), max(1, m_gridRc.Height()), bp, &sbPos, m_doc.ev, m_doc.evCount);
	if (sbHit == 3) {
		ScStaffZoomPxBeat(&m_ui, -4);
		PersistUiGeom();
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		SetCapture();
		return;
	}
	if (sbHit == 4) {
		ScStaffZoomPxBeat(&m_ui, 4);
		PersistUiGeom();
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		SetCapture();
		return;
	}
	if (sbHit == 5) {
		ScStaffZoomStaffScale(&m_ui, -5);
		PersistUiGeom();
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		SetCapture();
		return;
	}
	if (sbHit == 6) {
		ScStaffZoomStaffScale(&m_ui, 5);
		PersistUiGeom();
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		SetCapture();
		return;
	}
	const int pageW = max(1, m_gridRc.Width());
	const int pageH = max(1, m_gridRc.Height());
	if (sbHit == 1) {
		m_sbDrag = 1;
		if (ScStaffPtOnVertThumb(&m_ui, pageH, bodyRel, viewRel, bp)) {
			m_sbDragScroll0 = m_ui.scrollY;
			m_sbDragAnchor = bp.y;
		} else
			m_ui.scrollY = sbPos;
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		SetCapture();
		return;
	}
	if (sbHit == 2) {
		m_sbDrag = 2;
		if (ScStaffPtOnHorzThumb(&m_ui, pageW, bodyRel, bodyRel, bp, m_doc.ev, m_doc.evCount)) {
			m_sbDragScroll0 = m_ui.scrollX;
			m_sbDragAnchor = bp.x;
		} else
			m_ui.scrollX = sbPos;
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		SetCapture();
		return;
	}
	if (m_stripDraw.GetSafeHwnd()) {
		int draw = m_stripDraw.GetCurSel();
		if (draw >= 0) m_ui.stripDraw = draw;
	}
	int lane = 0, scol = 0, sval = 0;
	int bandTr = 0, bandKind = 0, bandCol = 0, bandVal = 0, tempoCol = 0, tempoBpm = 0;
	int foldTr = -1, foldKind = -1;
	if (ScStaffHitFoldTarget(m_trackRc, m_gridRc, &m_ui, point, &foldTr, &foldKind)) {
		ScStaffToggleFold(&m_ui, foldTr, foldKind);
		if (foldKind < 0 && foldTr >= 0 && !m_ui.folded[foldTr]) m_ui.visible[foldTr] = 1;
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (ScStaffHitGlobalTempoBand(m_gridRc, &m_ui, point, &tempoCol, &tempoBpm, m_doc.ev, m_doc.evCount)) {
		ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
		m_ui.globalTempoStrip[tempoCol] = (uint8_t)tempoBpm;
		m_ui.stripLineAnchorCol = tempoCol;
		m_ui.stripLineAnchorVal = tempoBpm;
		m_ui.bandEditTrack = -2;
		m_ui.bandEditKind = 0;
		m_ui.bandEditCol = tempoCol;
		m_ui.dragEv = -3000;
		SetCapture();
		InvalidateRect(m_gridRc, FALSE);
		return;
	}
	if (ScStaffHitPartBand(m_gridRc, &m_ui, point, &bandTr, &bandKind, &bandCol, &bandVal, m_doc.ev, m_doc.evCount)) {
		ScStaffEnsurePartBandFromDoc(&m_ui, m_doc.ev, m_doc.evCount, bandTr, bandKind, m_ui.bandEditBuf);
		m_ui.bandEditBuf[bandCol] = (uint8_t)bandVal;
		m_ui.stripLineAnchorCol = bandCol;
		m_ui.stripLineAnchorVal = bandVal;
		m_ui.bandEditTrack = bandTr;
		m_ui.bandEditKind = bandKind;
		m_ui.bandEditCol = bandCol;
		m_ui.dragEv = -3000;
		SetCapture();
		InvalidateRect(m_gridRc, FALSE);
		return;
	}
	if (ScStaffHitStrip(m_stripRc, &m_ui, point, &lane, &scol, &sval)) {
		m_ui.stripLineAnchorCol = scol;
		m_ui.stripLineAnchorVal = sval;
		m_ui.stripLineLane = lane;
		m_ui.strip[lane][scol] = (uint8_t)sval;
		m_ui.dragEv = -2000 - lane;
		SetCapture();
		InvalidateRect(m_stripRc, FALSE);
		return;
	}
	SetCapture();
	uint32_t rulerTick = 0;
	if (ScStaffHitRulerTick(m_gridRc, &m_ui, point, &rulerTick, m_doc.ev, m_doc.evCount)) {
		if (m_ui.transportMode == 2) {
			m_ui.loopATick = (int)rulerTick;
			if (m_ui.loopBTick >= 0 && m_ui.loopBTick <= m_ui.loopATick)
				m_ui.loopBTick = -1;
		} else if (m_ui.transportMode == 3) {
			m_ui.loopBTick = (int)rulerTick;
			if (m_ui.loopATick < 0) m_ui.loopATick = 0;
			if (m_ui.loopBTick <= m_ui.loopATick)
				m_ui.loopBTick = m_ui.loopATick + SC_PPQN * SC_MEASURE_BEATS;
		} else {
			m_ui.rulerDragOn = 1;
			m_ui.rulerT0 = m_ui.rulerT1 = rulerTick;
			ScStaffCommitMarker(&m_ui, rulerTick);
			SetCapture();
		}
		m_ui.transportMode = 0;
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (m_gridRc.PtInRect(point) && point.y >= ScStaffGridBodyTop(m_gridRc.top, &m_ui))
		ScStaffMoveMarkerToX(&m_ui, m_gridRc, m_doc.ev, m_doc.evCount, point.x);
	int snapTr = -1;
	if (ScStaffSnapMarkerToToneExcClick(m_gridRc, m_trackRc, &m_ui, m_doc.ev, m_doc.evCount, point, &snapTr)) {
		m_curCh = snapTr;
		m_ch.SetCurSel(m_curCh);
		m_ui.visible[snapTr] = 1;
		savedata.sasamiFmPartMask = ScStaffPackPartMask(&m_ui);
		InvalidateRect(m_bodyRc, FALSE);
	}
	{
		int msTr = -1;
		const int ms = ScStaffHitMuteSolo(m_trackRc, &m_ui, point, &msTr);
		if (ms && msTr >= 0) {
			if (ms == 1) m_ui.mute[msTr] ^= 1;
			else if (nFlags & MK_CONTROL) {
				const int was = m_ui.solo[msTr];
				for (int i = 0; i < 32; i++) m_ui.solo[i] = 0;
				m_ui.solo[msTr] = was ? 0 : 1;
			} else m_ui.solo[msTr] ^= 1;
			InvalidateRect(m_trackRc, FALSE);
			return;
		}
	}
	int gaugeZone = SC_GAUGE_NONE;
	const int gaugeTrack = ScStaffHitGauge(m_trackRc, &m_ui, point, &gaugeZone);
	if (gaugeTrack >= 0 && gaugeZone != SC_GAUGE_NONE) {
		m_curCh = gaugeTrack;
		m_ch.SetCurSel(m_curCh);
		if (gaugeZone == SC_GAUGE_CLEF)
			CycleClefTrack(gaugeTrack);
		else
			OpenVoiceEditor();
		return;
	}
	int tr = ScStaffHitTrack(m_trackRc, &m_ui, point);
	if (tr >= 0) {
		int enTr = -1;
		if (ScStaffHitPartEnable(m_trackRc, &m_ui, point, &enTr) >= 0) {
			m_ui.visible[enTr] = m_ui.visible[enTr] ? 0 : 1;
			savedata.sasamiFmPartMask = ScStaffPackPartMask(&m_ui);
			UpdateScrollBars();
			InvalidateRect(m_bodyRc, FALSE);
			return;
		}
		m_curCh = tr;
		m_ch.SetCurSel(m_curCh);
		m_ui.visible[tr] = 1;
		RefreshStrip();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	PlaceOrEditAt(point);
}

void CSasamiFmScoreDlg::OnMouseMove(UINT nFlags, CPoint point)
{
	if ((nFlags & MK_LBUTTON) && m_ui.rulerDragOn) {
		uint32_t rt = 0;
		if (ScStaffHitRulerTick(m_gridRc, &m_ui, point, &rt, m_doc.ev, m_doc.evCount)) {
			m_ui.rulerT1 = rt;
			ScStaffSelectTickRange(&m_ui, m_doc.ev, m_doc.evCount, 1, m_ui.rulerT0, m_ui.rulerT1, -1);
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if ((nFlags & MK_LBUTTON) && m_ui.marqueeOn) {
		m_ui.marqueeX1 = point.x;
		m_ui.marqueeY1 = point.y;
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if ((nFlags & MK_LBUTTON) && m_sbDrag) {
		CPoint bp(point.x - m_bodyRc.left, point.y - m_bodyRc.top);
		CRect bodyRel(0, 0, m_bodyRc.Width(), m_bodyRc.Height());
		CRect viewRel(0, 0, m_gridRc.Width(), m_trackRc.bottom - m_bodyRc.top);
		const int pageW = max(1, m_gridRc.Width());
		const int pageH = max(1, m_gridRc.Height());
		if (m_sbDrag == 1)
			m_ui.scrollY = ScStaffMapVertScrollDrag(&m_ui, pageH, bodyRel, viewRel,
				bp.y, m_sbDragAnchor, m_sbDragScroll0);
		else
			m_ui.scrollX = ScStaffMapHorzScrollDrag(&m_ui, pageW, bodyRel, bodyRel,
				bp.x, m_sbDragAnchor, m_sbDragScroll0, m_doc.ev, m_doc.evCount);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	int gaugeZone = SC_GAUGE_NONE;
	const int onGauge = (ScStaffHitGauge(m_trackRc, &m_ui, point, &gaugeZone) >= 0 &&
		gaugeZone != SC_GAUGE_NONE);
	const int onCtrlStrip = ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, point, NULL);
	CPoint bp(point.x - m_bodyRc.left, point.y - m_bodyRc.top);
	CRect bodyRel(0, 0, m_bodyRc.Width(), m_bodyRc.Height());
	CRect viewRel(0, 0, m_gridRc.Width(), m_trackRc.bottom - m_bodyRc.top);
	int sbDummy = 0;
	const int onScroll = ScStaffHitScroll(bodyRel, bodyRel, viewRel, &m_ui,
		max(1, m_gridRc.Width()), max(1, m_gridRc.Height()), bp, &sbDummy, m_doc.ev, m_doc.evCount);
	const int onBand = ScStaffPtInBandEditZone(m_gridRc, m_stripRc, &m_ui, point, m_doc.ev, m_doc.evCount);
	if (onScroll) {
		::SetCursor(::LoadCursor(NULL, IDC_ARROW));
		m_ui.hoverValid = 0;
	} else if (onBand) {
		HCURSOR bc = ScStaffDrawCursorPick(&m_drawCursors, m_ui.stripDraw);
		if (bc) ::SetCursor(bc);
	} else if (onGauge || onCtrlStrip) {
		::SetCursor(::LoadCursor(NULL, IDC_HAND));
		m_ui.hoverValid = 0;
	} else if (m_gridRc.PtInRect(point) && m_noteCur && !onScroll && !onBand)
		::SetCursor(m_noteCur);
	UpdateHover(point);
	UpdateHoverStatus(point);
	if (!(nFlags & MK_LBUTTON)) {
		if (m_ui.hoverValid)
			InvalidateRect(m_gridRc, FALSE);
		CCustomBlurDialogExBase::OnMouseMove(nFlags, point);
		return;
	}
	if (m_ui.dragEv == -3000) {
		int ncol = 0, nval = 0;
		if (m_ui.bandEditTrack == -2) {
			if (ScStaffBandColValFromPt(m_gridRc, &m_ui, 0, 0, 1, point, &ncol, &nval, m_doc.ev, m_doc.evCount)) {
				ScStaffBandDragStroke(&m_ui, m_ui.globalTempoStrip, m_ui.stripLineAnchorCol, m_ui.stripLineAnchorVal, ncol, nval, 1);
				m_ui.bandEditCol = ncol;
				InvalidateRect(m_gridRc, FALSE);
			}
		} else if (m_ui.bandEditTrack >= 0) {
			if (ScStaffBandColValFromPt(m_gridRc, &m_ui, m_ui.bandEditTrack, m_ui.bandEditKind, 0, point, &ncol, &nval, m_doc.ev, m_doc.evCount)) {
				ScStaffBandDragStroke(&m_ui, m_ui.bandEditBuf, m_ui.stripLineAnchorCol, m_ui.stripLineAnchorVal, ncol, nval, 0);
				m_ui.bandEditCol = ncol;
				InvalidateRect(m_gridRc, FALSE);
			}
		}
	} else if (m_ui.dragEv <= -2000) {
		int lane = -1, scol = 0, sval = 0;
		if (!ScStaffHitStrip(m_stripRc, &m_ui, point, &lane, &scol, &sval)) {
			lane = -(m_ui.dragEv + 2000);
			if (lane < 0) lane = 0;
			if (lane >= SC_STRIP_LANES_MAX) lane = 0;
			const int left = ScStaffGridLeftPx(m_stripRc.left, &m_ui, m_doc.ev, m_doc.evCount);
			const int step = ScStaffStripStepTicks(&m_ui);
			const int colMax = ScStaffStripColCount(&m_ui);
			const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
			uint32_t tick = ScStaffXToTick(point.x, m_ui.scrollX, left, pxBeat, step);
			scol = ScStaffStripTickToCol(&m_ui, tick);
			if (scol < 0) scol = 0;
			if (scol >= colMax) scol = colMax - 1;
			sval = 64;
		}
		if (lane < 0) lane = 0;
		if (lane >= SC_STRIP_LANES_MAX) lane = SC_STRIP_LANES_MAX - 1;
		ScStaffBandDragStroke(&m_ui, m_ui.strip[lane],
			m_ui.stripLineAnchorCol, m_ui.stripLineAnchorVal, scol, sval, 0);
		InvalidateRect(m_stripRc, FALSE);
	} else if (m_ui.dragMode == 2 && (m_ui.nSel > 0 || m_ui.selEv >= 0) &&
		(m_ui.tool == SC_TOOL_SELECT || m_ui.tool == SC_TOOL_PENCIL)) {
		const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
		const int dTick = ((point.x - m_dragLastX) * SC_PPQN) / max(1, pxBeat);
		const int gap = ScStaffLineGap(&m_ui);
		const int dSemi = (m_dragLastY - point.y) / max(1, gap / 2);
		if (dTick || dSemi) {
			if (!m_histDragPushed) { HistPush(); m_histDragPushed = 1; }
			if (ScStaffSelMoveBy(m_doc.ev, &m_doc.evCount, &m_ui, dTick, dSemi, 1)) {
				m_dragLastX = point.x;
				m_dragLastY = point.y;
				SyncPropFromSel();
				InvalidateRect(m_gridRc, FALSE);
			}
		}
	} else if (m_ui.dragEv >= 0 && m_ui.dragEv < m_doc.evCount) {
		ScEvent& e = m_doc.ev[m_ui.dragEv];
		if (e.kind == SC_EV_FM_NOTE && m_ui.dragMode == 1) {
			int dx = point.x - m_ui.dragOriginX;
			int dTicks = (dx * SC_PPQN) / max(1, m_ui.pxBeat);
			int nd = (int)e.dur + dTicks;
			if (nd < SC_PPQN / 8) nd = SC_PPQN / 8;
			if (nd > 32000) nd = 32000;
			e.dur = (uint16_t)nd;
			m_ui.dragOriginX = point.x;
			SyncPropFromSel();
			InvalidateRect(m_gridRc, FALSE);
		}
	}
	CCustomBlurDialogExBase::OnMouseMove(nFlags, point);
}

BOOL CSasamiFmScoreDlg::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
	if (nHitTest == HTCLIENT) {
		CPoint pt; ::GetCursorPos(&pt); ScreenToClient(&pt);
		if (ScStaffPtInBandEditZone(m_gridRc, m_stripRc, &m_ui, pt, m_doc.ev, m_doc.evCount)) {
			HCURSOR bc = ScStaffDrawCursorPick(&m_drawCursors, m_ui.stripDraw);
			if (bc) { ::SetCursor(bc); return TRUE; }
		}
		int zone = SC_GAUGE_NONE;
		if (ScStaffHitGauge(m_trackRc, &m_ui, pt, &zone) >= 0 && zone != SC_GAUGE_NONE) {
			::SetCursor(::LoadCursor(NULL, IDC_HAND));
			return TRUE;
		}
		if (ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, pt, NULL)) {
			::SetCursor(::LoadCursor(NULL, IDC_HAND));
			return TRUE;
		}
	}
	return CCustomBlurDialogExBase::OnSetCursor(pWnd, nHitTest, message);
}

void CSasamiFmScoreDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
	m_sbDrag = 0;
	if (m_ui.rulerDragOn) {
		ScStaffSelectTickRange(&m_ui, m_doc.ev, m_doc.evCount, 1, m_ui.rulerT0, m_ui.rulerT1, -1);
		m_ui.rulerDragOn = 0;
		InvalidateRect(m_bodyRc, FALSE);
	}
	if (m_ui.marqueeOn) {
		m_ui.marqueeX1 = point.x;
		m_ui.marqueeY1 = point.y;
		CRect r(min(m_ui.marqueeX0, m_ui.marqueeX1), min(m_ui.marqueeY0, m_ui.marqueeY1),
			max(m_ui.marqueeX0, m_ui.marqueeX1), max(m_ui.marqueeY0, m_ui.marqueeY1));
		if (r.Width() < 5 && r.Height() < 5)
			ScStaffSelClear(&m_ui);
		else
			ScStaffSelectInRect(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, r, 0);
		m_ui.marqueeOn = 0;
		InvalidateRect(m_bodyRc, FALSE);
	}
	if (m_ui.dragEv == -3000) {
		if (m_ui.bandEditTrack == -2) {
			ScStaffApplyGlobalTempoToDocFm(&m_doc, &m_ui);
		} else if (m_ui.bandEditTrack >= 0) {
			ScStaffApplyPartBandToDocFm(&m_doc, m_ui.bandEditTrack, m_ui.bandEditKind, m_ui.bandEditBuf, &m_ui);
		}
		m_ui.bandEditTrack = -1;
		m_ui.stripLineAnchorCol = -1;
		InvalidateRect(m_gridRc, FALSE);
		m_ui.dragEv = -1;
	} else if (m_ui.dragEv <= -2000) {
		ScStaffApplyStripToDocFm(&m_doc, m_curCh, &m_ui);
		m_ui.dragEv = -1;
	} else {
		m_ui.dragEv = -1;
	}
	m_ui.dragMode = 0;
	m_histDragPushed = 0;
	ReleaseCapture();
	CCustomBlurDialogExBase::OnLButtonUp(nFlags, point);
}

void CSasamiFmScoreDlg::OpenNotePropsForSel()
{
	if (m_ui.selEv < 0 || m_ui.selEv >= m_doc.evCount) return;
	ScEvent& e = m_doc.ev[m_ui.selEv];
	if (e.kind != SC_EV_FM_NOTE) return;
	SyncPropFromSel();
	CSasamiNotePropsDlg::OpenForEvent(this, &e, 1, (int)e.ch + 1);
}

void CSasamiFmScoreDlg::OnLButtonDblClk(UINT nFlags, CPoint point)
{
	const int capH = CCC_GetCustomCaptionHeight(m_hWnd);
	if (capH > 0 && point.y >= 0 && point.y < capH) {
		CCustomBlurDialogExBase::OnLButtonDblClk(nFlags, point);
		return;
	}
	{
		int msTr = -1;
		if (ScStaffHitMuteSolo(m_trackRc, &m_ui, point, &msTr)) {
			OnLButtonDown(nFlags, point);
			return;
		}
	}
	int tempoCol = 0, tempoBpm = 0;
	if (ScStaffHitGlobalTempoBand(m_gridRc, &m_ui, point, &tempoCol, &tempoBpm, m_doc.ev, m_doc.evCount)) {
		int bpm = tempoBpm;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"テンポ", L"BPM (40–300)", bpm, 40, 300, &bpm) == IDOK) {
			ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
			ScStaffBandFillHoldSegment(m_ui.globalTempoStrip, ScStaffStripColCount(&m_ui), tempoCol, bpm, 40, 255);
			ScStaffApplyGlobalTempoToDocFm(&m_doc, &m_ui);
			InvalidateRect(m_gridRc, FALSE);
		}
		return;
	}
	int bandTr = 0, bandKind = 0, bandCol = 0, bandVal = 0;
	if (ScStaffHitPartBand(m_gridRc, &m_ui, point, &bandTr, &bandKind, &bandCol, &bandVal, m_doc.ev, m_doc.evCount)) {
		int val = bandVal;
		if (CSasamiSimpleInputDlg::AskNumber(this, ScStaffPartBandName(bandKind),
			L"Value (0–127)", val, 0, 127, &val) == IDOK) {
			ScStaffEnsurePartBandFromDoc(&m_ui, m_doc.ev, m_doc.evCount, bandTr, bandKind, m_ui.bandEditBuf);
			m_ui.bandEditBuf[bandCol] = (uint8_t)val;
			ScStaffApplyPartBandToDocFm(&m_doc, bandTr, bandKind, m_ui.bandEditBuf, &m_ui);
			InvalidateRect(m_gridRc, FALSE);
		}
		return;
	}
	int ctrlTr = -1;
	int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, point, &ctrlTr);
	if (ctrl >= 0) {
		m_ui.selEv = ctrl;
		m_curCh = m_doc.ev[ctrl].ch;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		if (m_doc.ev[ctrl].kind == SC_EV_FM_VOICE)
			m_ui.markerTick = m_doc.ev[ctrl].tick;
		OpenVoiceEditor();
		return;
	}
	int gaugeZone = SC_GAUGE_NONE;
	const int gaugeTrack = ScStaffHitGauge(m_trackRc, &m_ui, point, &gaugeZone);
	if (gaugeTrack >= 0 && gaugeZone != SC_GAUGE_NONE) {
		m_curCh = gaugeTrack;
		m_ch.SetCurSel(m_curCh);
		if (gaugeZone == SC_GAUGE_CLEF)
			CycleClefTrack(gaugeTrack);
		else
			OpenVoiceEditor();
		return;
	}
	int hitTr = -1;
	int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, point, &hitTr);
	if (hit >= 0) {
		m_ui.selEv = hit;
		m_curCh = m_doc.ev[hit].ch;
		m_ch.SetCurSel(m_curCh);
		OpenNotePropsForSel();
	}
	CCustomBlurDialogExBase::OnLButtonDblClk(nFlags, point);
}

BOOL CSasamiFmScoreDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	if (nFlags & MK_CONTROL) {
		int nb = m_ui.pxBeat + (zDelta > 0 ? 4 : -4);
		if (nb < SC_PX_BEAT_MIN) nb = SC_PX_BEAT_MIN;
		if (nb > SC_PX_BEAT_MAX) nb = SC_PX_BEAT_MAX;
		m_ui.pxBeat = nb;
		int ns = m_ui.staffScale + (zDelta > 0 ? 5 : -5);
		if (ns < SC_STAFF_SCALE_MIN) ns = SC_STAFF_SCALE_MIN;
		if (ns > SC_STAFF_SCALE_MAX) ns = SC_STAFF_SCALE_MAX;
		m_ui.staffScale = ns;
		UpdateScrollBars();
		PersistUiGeom();
	} else if (nFlags & MK_SHIFT) {
		m_ui.scrollX -= (zDelta / WHEEL_DELTA) * m_ui.pxBeat * 2;
		if (m_ui.scrollX < 0) m_ui.scrollX = 0;
		UpdateScrollBars();
	} else {
		m_ui.scrollY -= (zDelta / WHEEL_DELTA) * max(12, ScStaffH(&m_ui) / 2);
		if (m_ui.scrollY < 0) m_ui.scrollY = 0;
		UpdateScrollBars();
	}
	InvalidateRect(m_bodyRc, FALSE);
	return TRUE;
}

void CSasamiFmScoreDlg::OnCbnSelchangeCh()
{
	int s = m_ch.GetCurSel();
	if (s >= 0 && s < SC_FM_TOTAL) {
		ScStaffSavePartStrip(&m_ui, m_curCh);
		m_curCh = s;
		m_ui.visible[s] = 1;
		m_ui.markerSolidTrack = s;
		if (m_ui.folded[s]) m_ui.folded[s] = 0;
		ScStaffRevealTrack(&m_ui, s, m_gridRc.Height());
		ScStaffLoadPartStrip(&m_ui, m_curCh);
		SyncStripCombos();
		m_ui.helpTopic = SC_HELP_CH_PART;
		RefreshStrip();
		LayoutChrome();
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		UpdateHelpBar();
	}
}

void CSasamiFmScoreDlg::OnBnClickedPencil()
{
	m_ui.tool = SC_TOOL_PENCIL;
	m_ui.helpTopic = SC_HELP_PENCIL;
	UpdateNoteCursor();
	UpdateHelpBar();
}
void CSasamiFmScoreDlg::OnBnClickedErase()
{
	m_ui.tool = SC_TOOL_ERASER;
	m_ui.helpTopic = SC_HELP_ERASER;
	UpdateNoteCursor();
	UpdateHelpBar();
}
void CSasamiFmScoreDlg::OnBnClickedSel()
{
	m_ui.tool = SC_TOOL_SELECT;
	m_ui.helpTopic = SC_HELP_SELECT;
	UpdateNoteCursor();
	UpdateHelpBar();
}

void CSasamiFmScoreDlg::OnBnClickedPal()
{
	CRect r;
	m_btnPal.GetWindowRect(&r);
	CSasamiNotePaletteDlg::OpenNear(this, CPoint(r.left, r.bottom + 4));
}

LRESULT CSasamiFmScoreDlg::OnPalDur(WPARAM w, LPARAM l)
{
	if ((l & SASAMI_PAL_CMD) == SASAMI_PAL_CMD) {
		const int cmdId = (int)(l & 0xFF);
		if ((cmdId >= SASAMI_PAL_CMD_METER_24 && cmdId <= SASAMI_PAL_CMD_TR_ALL_MINUS)
			|| (cmdId >= SASAMI_PAL_CMD_METER_14 && cmdId <= SASAMI_PAL_CMD_METER_74)
			|| cmdId == SASAMI_PAL_CMD_CLEF_AUTO
			|| (cmdId >= SASAMI_PAL_CMD_KEY_BASE && cmdId < SASAMI_PAL_CMD_KEY_BASE + 15)) {
			ApplyLayoutPalCmd(cmdId);
			return 0;
		}
		switch (cmdId) {
		case SASAMI_PAL_CMD_FIT: m_ui.helpTopic = SC_HELP_FIT; break;
		case SASAMI_PAL_CMD_TEMPO: m_ui.helpTopic = SC_HELP_TEMPO; break;
		case SASAMI_PAL_CMD_PENCIL: m_ui.helpTopic = SC_HELP_PENCIL; break;
		case SASAMI_PAL_CMD_ERASE: m_ui.helpTopic = SC_HELP_ERASER; break;
		case SASAMI_PAL_CMD_SEL: m_ui.helpTopic = SC_HELP_SELECT; break;
		case SASAMI_PAL_CMD_MARK: m_ui.helpTopic = SC_HELP_MARK; break;
		case SASAMI_PAL_CMD_TIE: m_ui.helpTopic = SC_HELP_TIE; break;
		case SASAMI_PAL_CMD_LOOP_START: m_ui.helpTopic = SC_HELP_LOOP_START; break;
		case SASAMI_PAL_CMD_LOOP_END: m_ui.helpTopic = SC_HELP_LOOP_END; break;
		case SASAMI_PAL_CMD_PED_ON: m_ui.helpTopic = SC_HELP_PED_ON; break;
		case SASAMI_PAL_CMD_PED_OFF: m_ui.helpTopic = SC_HELP_PED_OFF; break;
		case SASAMI_PAL_CMD_SVIB: m_ui.helpTopic = SC_HELP_SVIB; break;
		case SASAMI_PAL_CMD_STREM: m_ui.helpTopic = SC_HELP_STREM; break;
		case SASAMI_PAL_CMD_SPAN: m_ui.helpTopic = SC_HELP_SPAN; break;
		case SASAMI_PAL_CMD_SPORTA: m_ui.helpTopic = SC_HELP_SPORTA; break;
		case SASAMI_PAL_CMD_SVIB_OFF: m_ui.helpTopic = SC_HELP_SVIB; break;
		case SASAMI_PAL_CMD_MARK_REPLACE: m_ui.helpTopic = SC_HELP_REPLACE; break;
		case SASAMI_PAL_CMD_MARK_STACK: m_ui.helpTopic = SC_HELP_NEST; break;
		case SASAMI_PAL_CMD_OTTAVA_LOCO: m_ui.helpTopic = SC_HELP_LOCO; break;
		case SASAMI_PAL_CMD_OTTAVA_8VA: case SASAMI_PAL_CMD_OTTAVA_8VB:
		case SASAMI_PAL_CMD_OTTAVA_16VA: case SASAMI_PAL_CMD_OTTAVA_16VB:
		case SASAMI_PAL_CMD_OTTAVA_32VA: case SASAMI_PAL_CMD_OTTAVA_32VB:
			m_ui.helpTopic = SC_HELP_OTTAVA; break;
		default: break;
		}
		UpdateHelpBar();
		switch (cmdId) {
		case SASAMI_PAL_CMD_FIT:
			m_ui.snapFit ^= 1;
			InvalidateRect(m_gridRc, FALSE);
			return 0;
		case SASAMI_PAL_CMD_TEMPO:
			m_ui.tool = SC_TOOL_TEMPO;
			UpdateNoteCursor();
			return 0;
		case SASAMI_PAL_CMD_PENCIL:
			ScStaffSelClear(&m_ui);
			m_ui.marqueeOn = 0;
			OnBnClickedPencil();
			return 0;
		case SASAMI_PAL_CMD_ERASE: OnBnClickedErase(); return 0;
		case SASAMI_PAL_CMD_SEL: OnBnClickedSel(); return 0;
		case SASAMI_PAL_CMD_MARK: OnBnClickedMark(); return 0;
		case SASAMI_PAL_CMD_LOOP_A: OnBnClickedLoopA(); return 0;
		case SASAMI_PAL_CMD_LOOP_B: OnBnClickedLoopB(); return 0;
		case SASAMI_PAL_CMD_LOOP_CLR: OnBnClickedLoopClr(); return 0;
		case SASAMI_PAL_CMD_MARK_REPLACE:
			m_ui.markStack = 0;
			savedata.sasamiMarkStack = 0;
			m_status.SetWindowText(LL14(L"マーク配置: 1重（同じ位置にもう一度＝消す）", L"Mark place: single (same spot again = remove)", L"Placement: simple (même endroit = supprimer)", L"Posizione: singola (stesso punto = rimuovi)", L"Colocación: simple (mismo sitio = quitar)", L"마크 배치: 1중 (같은 위치 다시 = 삭제)", L"标记放置: 单层（同位置再放=删除）", L"وضع العلامة: مفرد (نفس الموضع = حذف)", L"Размещение: одно (то же место = удалить)", L"Zeichen: einfach (gleiche Stelle = löschen)", L"Marcação: simples (mesmo local = remover)", L"Markering: enkel (zelfde plek = wissen)", L"Znacznik: pojedynczy (to samo miejsce = usuń)", L"İşaret: tek (aynı yer = sil)"));
			return 0;
		case SASAMI_PAL_CMD_MARK_STACK:
			m_ui.markStack = 1;
			savedata.sasamiMarkStack = 1;
			m_status.SetWindowText(LL14(L"マーク配置: ネスト（同じ位置に積み上げ）", L"Mark place: nest (stack at same spot)", L"Placement: nid (empiler au même endroit)", L"Posizione: nest (impila sullo stesso punto)", L"Colocación: anidar (apilar en el mismo sitio)", L"마크 배치: 중첩 (같은 위치에 쌓기)", L"标记放置: 嵌套（同位置叠加）", L"وضع العلامة: تداخل (تكديس بنفس الموضع)", L"Размещение: вложение (стек на том же месте)", L"Zeichen: Nest (stapeln an gleicher Stelle)", L"Marcação: aninhar (empilhar no mesmo local)", L"Markering: nest (stapelen opzelfde plek)", L"Znacznik: zagnieżdżenie (stos w tym samym miejscu)", L"İşaret: yuva (aynı yerde yığ)"));
			return 0;
		case SASAMI_PAL_CMD_TIE:
			m_ui.tool = SC_TOOL_TIE;
			UpdateNoteCursor();
			return 0;
		case SASAMI_PAL_CMD_LOOP_START:
		case SASAMI_PAL_CMD_LOOP_END: {
			uint32_t atTick = m_ui.markerTick;
			const int ch = m_curCh;
			if (m_ui.tool == SC_TOOL_ERASER) {
				const uint8_t kind = (cmdId == SASAMI_PAL_CMD_LOOP_END) ? SC_EV_FM_LOOP_END : SC_EV_FM_LOOP_START;
				const int n = ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, kind);
				if (n > 0) {
					RefreshStrip();
					InvalidateRect(m_bodyRc, FALSE);
					CString st;
					st.Format(L"Deleted %d mark(s) at red bar (FM %d)", n, ch + 1);
					m_status.SetWindowText(st);
				} else {
					m_status.SetWindowText(LL14(L"赤バー位置に |: / :| はありません — 消しゴム+譜表クリックも可", L"No |: / :| at red bar — Eraser+click staff also works", L"Pas de |: / :| à la barre rouge — Gomme+clic sur la portée aussi", L"Nessun |: / :| sulla barra rossa — Gomma+clic sul rigo anche", L"No hay |: / :| en la barra roja — Borrar+clic en el pentagrama también", L"빨간 바에 |: / :| 없음 — 지우개+보표 클릭도 가능", L"红条处无 |: / :| — 橡皮+点击谱表也可", L"لا |: / :| عند الشريط الأحمر — الممحاة+النقر على المدرج أيضًا", L"Нет |: / :| на красной метке — ластик+клик по нотоносцу тоже", L"Kein |: / :| an roter Markierung — Radierer+Klick auf Notenzeile auch", L"Sem |: / :| na barra vermelha — borracha+clique na pauta também", L"Geen |: / :| op rode balk — gum+klik op notenbalk ook", L"Brak |: / :| na czerwonym pasku — gumka+klik pięciolinii też", L"Kırmızı çubukta |: / :| yok — silgi+porte tıklama da çalışır"));
				}
				return 0;
			}
			int ok = 0;
			uint8_t placedKind = SC_EV_FM_LOOP_START;
			if (cmdId == SASAMI_PAL_CMD_LOOP_START) {
				placedKind = SC_EV_FM_LOOP_START;
				if (!m_ui.markStack
					&& ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)ch, SC_EV_FM_LOOP_START)) {
					ok = ScFmAddLoopStart(&m_doc, atTick, ch, 2, 0);
				} else {
					int n = 2;
					if (CSasamiSimpleInputDlg::AskNumber(this, L"ループ開始 |:",
						L"繰り返し回数 (1–99)", 2, 1, 99, &n) != IDOK)
						return 0;
					ok = ScFmAddLoopStart(&m_doc, atTick, ch, n, m_ui.markStack);
				}
			} else {
				placedKind = SC_EV_FM_LOOP_END;
				ok = ScFmAddLoopEnd(&m_doc, atTick, ch, m_ui.markStack);
			}
			if (ok) {
				m_ui.visible[ch] = 1;
				RefreshStrip();
				InvalidateRect(m_bodyRc, FALSE);
				CString st;
				const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)ch, placedKind);
				if (!m_ui.markStack && !still)
					st.Format(L"FM ch %d mark removed @ %u", ch + 1, (unsigned)atTick);
				else
					st.Format(L"FM ch %d mark @ %u (red bar)", ch + 1, (unsigned)atTick);
				m_status.SetWindowText(st);
			}
			return 0;
		}
		case SASAMI_PAL_CMD_PED_ON:
		case SASAMI_PAL_CMD_PED_OFF:
			m_status.SetWindowText(LL14(L"ペダルは MIDI 専用（FM譜面では未使用）です。", L"Pedal is MIDI-only (not used on FM score).", L"Pédale réservée au MIDI (non utilisée en FM).", L"Pedale solo MIDI (non usata su spartito FM).", L"Pedal solo MIDI (no se usa en partitura FM).", L"페달은 MIDI 전용(FM 악보 미사용).", L"踏板仅限 MIDI（FM 谱面不用）。", L"الدواسة لـ MIDI فقط (غير مستخدمة في FM).", L"Педаль только для MIDI (не для FM).", L"Pedal nur MIDI (nicht in FM-Partitur).", L"Pedal só MIDI (não usado em partitura FM).", L"Pedaal alleen MIDI (niet in FM-partituur).", L"Pedał tylko MIDI (nie na partyturze FM).", L"Pedal yalnızca MIDI (FM skorda yok)."));
			return 0;
		case SASAMI_PAL_CMD_OTTAVA_8VA:
		case SASAMI_PAL_CMD_OTTAVA_8VB:
		case SASAMI_PAL_CMD_OTTAVA_16VA:
		case SASAMI_PAL_CMD_OTTAVA_16VB:
		case SASAMI_PAL_CMD_OTTAVA_32VA:
		case SASAMI_PAL_CMD_OTTAVA_32VB:
		case SASAMI_PAL_CMD_OTTAVA_LOCO: {
			uint32_t atTick = m_ui.markerTick;
			const int ch = m_curCh;
			int oct = 0;
			switch ((int)(l & 0xFF)) {
			case SASAMI_PAL_CMD_OTTAVA_8VA: oct = 1; break;
			case SASAMI_PAL_CMD_OTTAVA_8VB: oct = -1; break;
			case SASAMI_PAL_CMD_OTTAVA_16VA: oct = 2; break;
			case SASAMI_PAL_CMD_OTTAVA_16VB: oct = -2; break;
			case SASAMI_PAL_CMD_OTTAVA_32VA: oct = 3; break;
			case SASAMI_PAL_CMD_OTTAVA_32VB: oct = -3; break;
			default: oct = 0; break;
			}
			if (m_ui.tool == SC_TOOL_ERASER) {
				int n = ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, SC_EV_OTTAVA);
				n += ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, SC_EV_OTTAVA_END);
				if (n > 0) {
					RefreshStrip();
					InvalidateRect(m_bodyRc, FALSE);
					m_status.SetWindowText(LL14(L"赤バー位置のオッターバ/loco を削除しました", L"Deleted ottava/loco at red bar", L"Ottava/loco supprimé à la barre rouge", L"Ottava/loco eliminato sulla barra rossa", L"Ottava/loco borrado en la barra roja", L"빨간 바의 옥타바/loco 삭제", L"已删除红条处的八度/loco", L"تم حذف ottava/loco عند الشريط الأحمر", L"Удалены ottava/loco на красной метке", L"Ottava/loco an roter Markierung gelöscht", L"Ottava/loco apagado na barra vermelha", L"Ottava/loco op rode balk verwijderd", L"Usunięto ottava/loco na czerwonym pasku", L"Kırmızı çubuktaki ottava/loco silindi"));
				} else {
					m_status.SetWindowText(LL14(L"赤バー位置にオッターバはありません", L"No ottava at red bar", L"Pas d’ottava à la barre rouge", L"Nessuna ottava sulla barra rossa", L"No hay ottava en la barra roja", L"빨간 바에 옥타바 없음", L"红条处无八度记号", L"لا ottava عند الشريط الأحمر", L"Нет ottava на красной метке", L"Keine Ottava an roter Markierung", L"Sem ottava na barra vermelha", L"Geen ottava op rode balk", L"Brak ottavy na czerwonym pasku", L"Kırmızı çubukta ottava yok"));
				}
				return 0;
			}
			int ok = (oct == 0)
				? ScFmAddOttavaEnd(&m_doc, atTick, ch, m_ui.markStack)
				: ScFmAddOttava(&m_doc, atTick, ch, oct, m_ui.markStack);
			if (ok) {
				m_ui.visible[ch] = 1;
				ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
				RefreshStrip();
				InvalidateRect(m_bodyRc, FALSE);
				CString st;
				const uint8_t kind = (oct == 0) ? SC_EV_OTTAVA_END : SC_EV_OTTAVA;
				const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)ch, kind);
				if (!m_ui.markStack && !still)
					st.Format(L"FM ch %d %s removed @ %u", ch + 1, ScStaffOttavaLabel(oct), (unsigned)atTick);
				else
					st.Format(L"FM ch %d %s @ red bar tick %u", ch + 1, ScStaffOttavaLabel(oct), (unsigned)atTick);
				m_status.SetWindowText(st);
			}
			return 0;
		}
		case SASAMI_PAL_CMD_SVIB:
		case SASAMI_PAL_CMD_STREM:
		case SASAMI_PAL_CMD_SPAN:
		case SASAMI_PAL_CMD_SPORTA:
		case SASAMI_PAL_CMD_SVIB_OFF: {
			const int ch = m_curCh;
			uint32_t atTick = m_ui.markerTick;
			const int ok = ScStaffAskAndPlaceSoftFx(this, m_doc.ev, &m_doc.evCount, atTick, ch,
				(int)(l & 0xFF), m_ui.markStack, m_ui.tool == SC_TOOL_ERASER);
			if (ok) {
				m_ui.visible[ch] = 1;
				RefreshStrip();
				PushDocToText();
				InvalidateRect(m_bodyRc, FALSE);
				m_status.SetWindowText(LL14(L"ソフトFXを赤バーに配置/更新しました", L"Soft FX placed/updated at red bar",
					L"FX place a la barre rouge", L"FX sulla barra rossa", L"FX en barra roja",
					L"빨간 바에 소프트 FX", L"已在红条放置软效果", L"FX عند الشريط الأحمر",
					L"FX на красной метке", L"FX an roter Markierung", L"FX na barra vermelha",
					L"FX op rode balk", L"FX na czerwonym pasku", L"FX kırmızı çubukta"));
			}
			return 0;
		}
		default:
			return 0;
		}
	}
	m_ui.tool = SC_TOOL_PENCIL;
	m_placeRest = (int)(l & 1);
	m_ui.placeRest = m_placeRest;
	m_ui.dotted = (l & 2) ? 1 : 0;
	m_ui.tuplet = (int)((l >> 4) & 0xF);
	if (m_ui.tuplet != 3 && m_ui.tuplet != 5 && m_ui.tuplet != 6 && m_ui.tuplet != 8)
		m_ui.tuplet = 0;
	m_ui.triplet = (m_ui.tuplet == 3) ? 1 : 0;
	m_accidental = (int)(signed char)((l >> 8) & 0xFF);
	m_ui.placeAccidental = m_accidental;
	int base = (int)((l >> 16) & 0xFFFF);
	if (base > 0) m_ui.baseDur = base;
	ScStaffRecomputePlaceDur(&m_ui);
	if ((int)w > 0) m_ui.placeDur = (int)w;
	if (m_ui.placeDur < 1) m_ui.placeDur = 1;
	if (m_placeRest) m_ui.helpTopic = SC_HELP_REST;
	else if (m_accidental != 0) m_ui.helpTopic = SC_HELP_ACCIDENTAL;
	else if (m_ui.tuplet) m_ui.helpTopic = SC_HELP_TUPLET;
	else m_ui.helpTopic = SC_HELP_PAL_NOTE;
	UpdateNoteCursor();
	UpdateHelpBar();
	InvalidateRect(m_gridRc, FALSE);
	return 0;
}

void CSasamiFmScoreDlg::OnBnClickedPropUpd()
{
	if (m_ui.selEv < 0 || m_ui.selEv >= m_doc.evCount) return;
	ScEvent& e = m_doc.ev[m_ui.selEv];
	if (e.kind != SC_EV_FM_NOTE) return;
	CString sn, sg, sv;
	m_edNote.GetWindowText(sn);
	m_edGt.GetWindowText(sg);
	m_edVel.GetWindowText(sv);
	int midi = _wtoi(sn);
	int gt = _wtoi(sg);
	int vel = _wtoi(sv);
	e.a = MidiToFmNoteByte(midi);
	if (gt < 1) gt = 1;
	if (gt > 32000) gt = 32000;
	e.dur = (uint16_t)gt;
	e.b = (uint8_t)(vel < 1 ? 1 : (vel > 127 ? 127 : vel));
	InvalidateRect(m_gridRc, FALSE);
}

void CSasamiFmScoreDlg::OnBnClickedTempo()
{
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
	const int colMax = ScStaffStripColCount(&m_ui);
	int col = ScStaffStripTickToCol(&m_ui, m_ui.markerTick);
	if (col < 0) col = 0;
	if (col >= colMax) col = colMax - 1;
	int bpm = (int)m_ui.globalTempoStrip[col];
	if (bpm < 40) bpm = ScStaffBpmFromTempoT(m_doc.tempoT);
	if (CSasamiSimpleInputDlg::AskNumber(this, L"テンポ", L"BPM at marker through next change (40–300)", bpm, 40, 300, &bpm) != IDOK)
		return;
	ScStaffApplyTempoAtMarkerFm(&m_doc, &m_ui, m_doc.ev, m_doc.evCount, m_ui.markerTick, bpm);
	CString s;
	s.Format(L"Marker: BPM %d cols %d–%d", bpm, col, ScStaffBandSegmentEndCol(m_ui.globalTempoStrip, colMax, col));
	m_status.SetWindowText(s);
	InvalidateRect(m_gridRc, FALSE);
}

void CSasamiFmScoreDlg::OnBnClickedVoice()
{
	if (ScStaffIsFmSsgTrack(1, m_curCh)) {
		CycleClefTrack(m_curCh);
		m_status.SetWindowText(LL14(
			L"SSG: 譜表切替（@neiro/Voiceなし）",
			L"SSG: clef cycle (no @neiro / Voice)",
			L"SSG: cycle clé (pas @neiro/Voice)",
			L"SSG: ciclo chiave (no @neiro/Voice)",
			L"SSG: ciclo clave (sin @neiro/Voice)",
			L"SSG: 음자리표 전환 (@neiro/Voice 없음)",
			L"SSG: 谱号循环（无@neiro/Voice）",
			L"SSG: تبديل المفتاح (بدون @neiro)",
			L"SSG: смена ключа (без @neiro/Voice)",
			L"SSG: Schlüssel wechseln (kein @neiro/Voice)",
			L"SSG: ciclo de clave (sem @neiro/Voice)",
			L"SSG: sleutel wisselen (geen @neiro/Voice)",
			L"SSG: zmiana klucza (bez @neiro/Voice)",
			L"SSG: anahtar döngüsü (@neiro/Voice yok)"));
		return;
	}
	if (ScStaffIsOpnaRhythmTrack(1, m_curCh)) {
		m_ui.clef[m_curCh] = 3;
		m_ui.clefAuto[m_curCh] = 0;
		m_status.SetWindowText(LL14(
			L"RHY: ドラム譜表固定（BD SD TOP HH TOM RIM）",
			L"RHY: drum staff fixed (BD SD TOP HH TOM RIM)",
			L"RHY: portée batterie fixe",
			L"RHY: pentagramma batteria fisso",
			L"RHY: pentagrama batería fijo",
			L"RHY: 드럼 보표 고정",
			L"RHY: 鼓谱固定",
			L"RHY: مدرج طبل ثابت",
			L"RHY: барабанный стан фиксирован",
			L"RHY: Schlagzeugsystem fest",
			L"RHY: pauta de bateria fixa",
			L"RHY: drumnotenbalk vast",
			L"RHY: pięciolinia perkusyjna stała",
			L"RHY: davul porte sabit"));
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCommand(9500, LL14(L"@neiro 選択…", L"Pick @neiro…", L"Choisir @neiro…", L"Scegli @neiro…", L"Elegir @neiro…", L"@neiro 선택…", L"选择@neiro…", L"اختيار @neiro…", L"Выбрать @neiro…", L"@neiro wählen…", L"Escolher @neiro…", L"@neiro kiezen…", L"Wybierz @neiro…", L"@neiro seç…"));
	menu.AddCommand(9501, LL14(L"カスタムVoice編集…", L"Edit custom Voice…", L"Éditer Voice…", L"Modifica Voice…", L"Editar Voice…", L"커스텀 Voice…", L"编辑自定义Voice…", L"تحرير Voice…", L"Ред. Voice…", L"Voice bearbeiten…", L"Editar Voice…", L"Voice bewerken…", L"Edytuj Voice…", L"Voice düzenle…"));
	CPoint pt; GetCursorPos(&pt);
	const UINT cmd = menu.Track(pt, this);
	if (cmd == 9500) PickBuiltinNeiro();
	else if (cmd == 9501) OpenVoiceEditor();
}

void CSasamiFmScoreDlg::PickBuiltinNeiro()
{
	int n = 0;
	if (CSasamiSimpleInputDlg::AskNumber(this,
		LL14(L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro", L"@neiro"),
		LL14(L"内蔵音色番号 0〜255", L"builtin neiro index 0..255", L"index neiro 0..255", L"indice neiro 0..255", L"índice neiro 0..255",
			L"내장 음색 번호 0..255", L"内置音色编号 0..255", L"فهرس neiro 0..255", L"индекс neiro 0..255", L"Neiro-Index 0..255", L"índice neiro 0..255", L"neiro-index 0..255", L"indeks neiro 0..255", L"neiro indeksi 0..255"),
		0, 0, 255, &n) != IDOK)
		return;
	HistPush();
	ScFmAddVoiceSelect(&m_doc, m_ui.markerTick, m_curCh, n, 0);
	RefreshToneLabels();
	InvalidateRect(m_bodyRc, FALSE);
	CString st;
	st.Format(LL14(L"@%d をパートに設定（内蔵）", L"@%d on part (builtin neiro)", L"@%d sur partie (neiro intégré)", L"@%d sulla parte (neiro builtin)", L"@%d en parte (neiro integrado)",
		L"@%d 파트에 설정 (내장)", L"@%d 已设到声部（内置）", L"@%d على الجزء (مدمج)", L"@%d на партии (встроенный)", L"@%d auf Part (eingebaut)", L"@%d na parte (builtin)", L"@%d op partij (ingebouwd)", L"@%d na partii (wbudowany)", L"@%d partide (yerleşik)"), n);
	m_status.SetWindowText(st);
}

int CSasamiFmScoreDlg::BuildToTemp(wchar_t* outPath, int outCch, uint32_t fromTick, uint32_t toTick)
{
	int anySolo = 0;
	for (int i = 0; i < m_ui.trackCount; i++) if (m_ui.solo[i]) { anySolo = 1; break; }
	ScFmDoc* tmp = (ScFmDoc*)HeapAlloc(GetProcessHeap(), 0, sizeof(ScFmDoc));
	if (!tmp) return 0;
	*tmp = m_doc;
	int w = 0;
	for (int i = 0; i < tmp->evCount; i++) {
		int ch = tmp->ev[i].ch;
		if (ch < 0 || ch >= m_ui.trackCount) continue;
		if (m_ui.mute[ch]) continue;
		if (anySolo && !m_ui.solo[ch]) continue;
		tmp->ev[w++] = tmp->ev[i];
	}
	tmp->evCount = w;
	if (fromTick > 0 && tmp->evCount > 0) {
		ScEvent* shifted = (ScEvent*)HeapAlloc(GetProcessHeap(), 0, sizeof(ScEvent) * (size_t)SC_EV_MAX);
		if (shifted) {
			int nn = 0;
			ScStaffCopyEventsFromMarker(tmp->ev, tmp->evCount, fromTick, shifted, SC_EV_MAX, &nn);
			memcpy(tmp->ev, shifted, sizeof(ScEvent) * (size_t)nn);
			tmp->evCount = nn;
			HeapFree(GetProcessHeap(), 0, shifted);
		}
	}
	/* 終端 tick 指定(その場再生の範囲切り出し)。窓長より後に始まるイベントを落とす。 */
	if (toTick > fromTick && tmp->evCount > 0) {
		const uint32_t winLen = toTick - fromTick;
		int w2 = 0;
		for (int i = 0; i < tmp->evCount; i++) {
			if (tmp->ev[i].tick < winLen) tmp->ev[w2++] = tmp->ev[i];
		}
		tmp->evCount = w2;
	}
	SasamiWriteFm* wr = (SasamiWriteFm*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SasamiWriteFm));
	if (!wr) { HeapFree(GetProcessHeap(), 0, tmp); return 0; }
	if (!ScFmDocToWrite(tmp, wr)) {
		HeapFree(GetProcessHeap(), 0, wr);
		HeapFree(GetProcessHeap(), 0, tmp);
		const wchar_t* why = ScGetLastWriteErr();
		m_status.SetWindowText(why && why[0] ? why : L"FPY build failed");
		return 0;
	}
	HeapFree(GetProcessHeap(), 0, tmp);
	uint8_t* bin = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, SASAMI_WRITE_MAX);
	if (!bin) { SasamiWriteFmClear(wr); HeapFree(GetProcessHeap(), 0, wr); return 0; }
	uint32_t sz = SasamiBuildFpy(wr, bin, SASAMI_WRITE_MAX);
	const int isFpy2 = wr->fpy2 ? 1 : 0;
	SasamiWriteFmClear(wr); HeapFree(GetProcessHeap(), 0, wr);
	if (!sz) {
		HeapFree(GetProcessHeap(), 0, bin);
		return 0;
	}
	wchar_t dir[MAX_PATH];
	GetTempPathW(MAX_PATH, dir);
	_snwprintf_s(outPath, outCch, _TRUNCATE, L"%sogg_sasami_fm.%s", dir, isFpy2 ? L"fpy2" : L"fpy");
	if (!SasamiWriteFileW(outPath, bin, sz)) {
		HeapFree(GetProcessHeap(), 0, bin);
		return 0;
	}
	wcsncpy_s(m_lastOut, outPath, _TRUNCATE);
	HeapFree(GetProcessHeap(), 0, bin);
	CString ok;
	ok.Format(L"OK %u bytes -> %s%s", sz, outPath, isFpy2 ? L" (FPY2 nest)" : L"");
	m_status.SetWindowText(ok);
	return 1;
}

void CSasamiFmScoreDlg::OnBnClickedSave()
{
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH)) return;
	const int wantFpy2 = ScFmDocNeedsFpy2(&m_doc) ? 1 : 0;
	CFileDialog dlg(FALSE, wantFpy2 ? L"fpy2" : L"fpy",
		wantFpy2 ? L"song.fpy2" : L"song.fpy",
		OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
		L"FPY2/FPY (*.fpy2;*.fpy)|*.fpy2;*.fpy||", this);
	if (dlg.DoModal() != IDOK) return;
	CString dest = dlg.GetPathName();
	/* Save: copy PCM beside fpy2 and rewrite paths to relative. */
	if (wantFpy2 || dest.Right(5).CompareNoCase(L".fpy2") == 0) {
		ScFmDocCommitPcmBesideFpy2(&m_doc, dest);
		/* Rebuild so embedded cmd26 paths are relative */
		if (!BuildToTemp(path, MAX_PATH)) return;
	}
	CopyFileW(path, dest, FALSE);
	wcsncpy_s(m_lastOut, dest, _TRUNCATE);
	m_status.SetWindowText(dest);
}

void CSasamiFmScoreDlg::SyncMeterFromDoc()
{
	ScStaffSetMeter(&m_ui, m_doc.numer > 0 ? m_doc.numer : 4, m_doc.denom > 0 ? m_doc.denom : 4);
}

void CSasamiFmScoreDlg::RefreshPartEnabled(int autoUsedParts)
{
	if (autoUsedParts)
		ScStaffAutoEnableUsedParts(&m_ui, NULL, &m_doc, m_doc.ev, m_doc.evCount);
	else
		ScStaffRefreshPartEnabled(&m_ui, NULL, &m_doc, m_doc.ev, m_doc.evCount, savedata.sasamiFmPartMask);
	savedata.sasamiFmPartMask = ScStaffPackPartMask(&m_ui);
	if (m_btnShowAll.GetSafeHwnd())
		m_btnShowAll.SetWindowText(m_ui.showCh32 ? L"16ch" : L"32ch");
	UpdateScrollBars();
}

void CSasamiFmScoreDlg::LoadFromDoc(const ScFmDoc& src)
{
	m_doc = src;
	m_ui.selEv = -1;
	m_ui.markerTick = 0;
	m_ui.playheadTick = 0;
	SyncMeterFromDoc();
	ScStaffApplyDocClef(&m_ui, m_doc.ev, m_doc.evCount);
	RefreshToneLabels();
	RefreshPartEnabled(1);
	RefreshStrip();
	ScStaffEnsureStripFromDoc(&m_ui, m_doc.ev, m_doc.evCount, m_curCh);
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiFmScoreDlg::OnBnClickedOpen()
{
	CFileDialog dlg(TRUE, L"mml", NULL, OFN_FILEMUSTEXIST,
		L"Text/MML/MIDI (*.mml;*.txt;*.dat;*.f;*.mid;*.midi)|*.mml;*.mml2;*.mml3;*.m;*.txt;*.dat;*.f;*.mid;*.midi|All|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	const CString path = dlg.GetPathName();
	if (path.Right(4).CompareNoCase(L".mid") == 0 || path.Right(5).CompareNoCase(L".midi") == 0
		|| path.Right(4).CompareNoCase(L".smf") == 0) {
		ImportStandardMidi(path);
		return;
	}
	if (path.Right(4).CompareNoCase(L".fpy") == 0) {
		m_status.SetWindowText(LL14(
			L".fpy はバイナリです — MML/.dat を開くか譜面で編集してください",
			L".fpy is binary — open MML/.dat source or edit on staff",
			L".fpy binaire — ouvrez MML/.dat", L".fpy binario — apri MML/.dat", L".fpy binario — abra MML/.dat",
			L".fpy binary", L".fpy 为二进制", L".fpy binary", L".fpy binary", L".fpy ist Binaer",
			L".fpy binario", L".fpy binair", L".fpy binarny", L".fpy ikili"));
		return;
	}
	const int bufCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* buf = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)bufCch * sizeof(wchar_t));
	if (!buf) return;
	int ok = 0;
	if (path.Right(2).CompareNoCase(L".f") == 0)
		ok = ScExtractOldFToText(path, buf, bufCch);
	else
		ok = ScLoadTextFileW(path, buf, bufCch);
	if (!ok) {
		HeapFree(GetProcessHeap(), 0, buf);
		m_status.SetWindowText(LL14(
			L"読込失敗", L"Load failed", L"Echec lecture", L"Caricamento fallito", L"Carga fallida",
			L"Load failed", L"读取失败", L"Load failed", L"Load failed", L"Laden fehlgeschlagen",
			L"Falha", L"Laden mislukt", L"Wczytywanie nieudane", L"Yukleme basarisiz"));
		return;
	}
	ScFmDoc* tmp = (ScFmDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScFmDoc));
	if (!tmp) {
		HeapFree(GetProcessHeap(), 0, buf);
		return;
	}
	wchar_t err[256];
	int errLine = 0;
	if (!ScCompileFmText(buf, tmp, &errLine, err, 256)) {
		CString st;
		st.Format(L"Compile line %d: %s", errLine, err);
		m_status.SetWindowText(st);
		ScFmDocClear(tmp);
		HeapFree(GetProcessHeap(), 0, tmp);
		HeapFree(GetProcessHeap(), 0, buf);
		return;
	}
	if (tmp->voiceCount < 1) {
		static const uint8_t kDefVoice[25] = {
			0x3B, 0x00, 0x00, 0x20, 0x28, 0x20, 0x1A, 0x0D, 0x9F, 0x9E, 0xDE, 0x9E,
			0x05, 0x05, 0x05, 0x05, 0x0F, 0x0B, 0x0C, 0x0B, 0x8A, 0xF6, 0x86, 0xF7, 0x1B
		};
		ScFmAllocVoice(tmp, kDefVoice);
	}
	LoadFromDoc(*tmp);
	ScFmDocClear(tmp);
	HeapFree(GetProcessHeap(), 0, tmp);
	if (CSasamiTextDlg* t = CSasamiTextDlg::Instance()) {
		if (::IsWindow(t->GetSafeHwnd()))
			t->SetFmTextFromScore(buf);
	}
	HeapFree(GetProcessHeap(), 0, buf);
	CString st;
	st.Format(L"Opened %s (%d events)", (LPCTSTR)path, m_doc.evCount);
	m_status.SetWindowText(st);
}

static void FmPreviewStopThunk(void* ctx);

void CSasamiFmScoreDlg::OnBnClickedPlay()
{
	if (m_ui.previewActive || ScStaffPreviewIsRunning()) {
		AutoArrangeStop();
		m_status.SetWindowText(LL14(L"停止。再生確認でもう一度。", L"Stopped. Preview again to play.", L"Arrêté. Aperçu pour relancer.", L"Fermato. Anteprima per ripartire.", L"Detenido. Vista previa para seguir.",
			L"정지. 미리듣기로 다시.", L"已停止。再按试听。", L"توقف. المعاينة للإعادة.", L"Стоп. Превью — снова.", L"Gestoppt. Vorschau startet erneut.", L"Parado. Prévia de novo.", L"Gestopt. Voorbeeld opnieuw.", L"Zatrzymano. Podgląd ponownie.", L"Durdu. Önizleme yeniden."));
		return;
	}
	ScStaffPreviewBindStop(FmPreviewStopThunk, this);
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH, m_ui.markerTick)) return;
	m_status.SetWindowText(LL14(L"譜面プレビュー…", L"Score preview…", L"Aperçu partition…", L"Anteprima partitura…", L"Vista previa…",
		L"악보 미리듣기…", L"乐谱预览…", L"معاينة النوتة…", L"Превью партитуры…", L"Partitur-Vorschau…", L"Prévia da partitura…", L"Partituurvoorbeeld…", L"Podgląd partytury…", L"Partisyon önizleme…"));
	int ok = ScStaffPreviewViaHost(path, &m_ui, m_doc.tempoT);
	if (!ok)
		ok = ScStaffPreviewViaWavout(path, &m_ui, m_doc.tempoT);
	if (!ok) {
		m_ui.previewActive = 0;
		SetPreviewBtn(0);
		m_status.SetWindowText(LL14(L"プレビュー失敗（ホスト／wavout）", L"Preview failed (host / wavout)", L"Échec aperçu", L"Anteprima non riuscita", L"Falló la vista previa",
			L"미리듣기 실패", L"预览失败", L"فشل المعاينة", L"Превью не удалось", L"Vorschau fehlgeschlagen", L"Falha na prévia", L"Voorbeeld mislukt", L"Podgląd nieudany", L"Önizleme başarısız"));
		return;
	}
	SetPreviewBtn(1);
	SetTimer(1, 16, NULL);
	CString st;
	st.Format(LL14(L"FMプレビュー tick %u — Spaceで停止", L"FM preview tick %u — Space to stop", L"Aperçu FM tick %u", L"Anteprima FM tick %u", L"Vista previa FM tick %u",
		L"FM 미리듣기 tick %u", L"FM预览 tick %u", L"معاينة FM tick %u", L"FM превью tick %u", L"FM-Vorschau tick %u", L"Prévia FM tick %u", L"FM-voorbeeld tick %u", L"Podgląd FM tick %u", L"FM önizleme tick %u"),
		(unsigned)m_ui.markerTick);
	m_status.SetWindowText(st);
	InvalidateRect(m_bodyRc, FALSE);
}


/* その場再生の範囲決定: (1)時間範囲選択 (2)ループA–B (3)選択音符の外接 (4)現在カーソル小節。 */
int CSasamiFmScoreDlg::ComputePreviewRange(uint32_t* pT0, uint32_t* pT1)
{
	uint32_t t0 = 0, t1 = 0;
	if (m_ui.selRangeValid && m_ui.selRangeT1 > m_ui.selRangeT0) {
		t0 = m_ui.selRangeT0; t1 = m_ui.selRangeT1;
	} else if (m_ui.loopATick >= 0 && m_ui.loopBTick > m_ui.loopATick) {
		t0 = (uint32_t)m_ui.loopATick; t1 = (uint32_t)m_ui.loopBTick;
	} else if (m_ui.nSel > 0) {
		uint32_t lo = 0xFFFFFFFFu, hi = 0; int found = 0;
		for (int k = 0; k < m_ui.nSel; k++) {
			const int idx = m_ui.selList[k];
			if (idx < 0 || idx >= m_doc.evCount) continue;
			const ScEvent& e = m_doc.ev[idx];
			if (e.kind != SC_EV_FM_NOTE && e.kind != SC_EV_FM_REST && e.kind != SC_EV_TIE) continue;
			if (e.tick < lo) lo = e.tick;
			const uint32_t end = e.tick + (e.dur ? e.dur : 1u);
			if (end > hi) hi = end;
			found = 1;
		}
		if (found) { t0 = lo; t1 = hi; }
	}
	if (t1 <= t0) {
		const int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
		const int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
		const uint32_t barStart = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, m_ui.markerTick, mn, md);
		int bn = mn, bd = md;
		ScStaffMeterAtTick(m_doc.ev, m_doc.evCount, barStart, mn, md, &bn, &bd);
		uint32_t barLen = (uint32_t)ScStaffMeterTicksPerMeasure(bn, bd);
		if (barLen == 0) barLen = (uint32_t)ScStaffTicksPerMeasure(&m_ui);
		if (barLen == 0) barLen = (uint32_t)(SC_PPQN * 4);
		t0 = barStart; t1 = barStart + barLen;
	}
	if (pT0) *pT0 = t0;
	if (pT1) *pT1 = t1;
	return (t1 > t0) ? 1 : 0;
}

/* 範囲を全パート(ミュート/ソロは尊重)で切り出して即試聴。Shift+Space / 右クリックから。 */
void CSasamiFmScoreDlg::PreviewRangeInstant()
{
	uint32_t t0 = 0, t1 = 0;
	if (!ComputePreviewRange(&t0, &t1)) return;
	if (m_ui.previewActive) {
		AutoArrangeStop();
	}
	ScStaffPreviewBindStop(FmPreviewStopThunk, this);
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH, t0, t1)) return;
	m_ui.markerTick = t0;
	int ok = ScStaffPreviewViaHost(path, &m_ui, m_doc.tempoT);
	if (!ok)
		ok = ScStaffPreviewViaWavout(path, &m_ui, m_doc.tempoT);
	if (!ok) {
		m_ui.previewActive = 0;
		SetPreviewBtn(0);
		m_status.SetWindowText(LL14(L"範囲試聴に失敗（ホスト／wavout）", L"Range preview failed (host / wavout)", L"Échec aperçu plage", L"Anteprima intervallo non riuscita", L"Falló vista previa de rango",
			L"범위 미리듣기 실패", L"范围试听失败", L"فشل معاينة النطاق", L"Превью диапазона не удалось", L"Bereichsvorschau fehlgeschlagen", L"Falha na prévia do intervalo", L"Bereikvoorbeeld mislukt", L"Podgląd zakresu nieudany", L"Aralık önizleme başarısız"));
		return;
	}
	SetPreviewBtn(1);
	SetTimer(1, 16, NULL);
	CString st;
	st.Format(LL14(L"範囲試聴 tick %u–%u — Spaceで停止", L"Range preview tick %u–%u — Space to stop", L"Aperçu plage tick %u–%u — Espace = stop", L"Anteprima intervallo tick %u–%u — Spazio = stop", L"Vista previa rango tick %u–%u — Espacio = stop",
		L"범위 미리듣기 tick %u–%u — Space 정지", L"范围试听 tick %u–%u — Space停止", L"معاينة النطاق tick %u–%u — Space للإيقاف", L"Превью диапазона tick %u–%u — Space = стоп", L"Bereichsvorschau tick %u–%u — Leertaste = Stop", L"Prévia intervalo tick %u–%u — Espaço = parar", L"Bereikvoorbeeld tick %u–%u — Spatie = stop", L"Podgląd zakresu tick %u–%u — Spacja = stop", L"Aralık önizleme tick %u–%u — Space = dur"),
		(unsigned)t0, (unsigned)t1);
	m_status.SetWindowText(st);
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiFmScoreDlg::OnBnClickedMark() { m_ui.transportMode = 1; }
void CSasamiFmScoreDlg::OnBnClickedLoopA() { m_ui.transportMode = 2; }
void CSasamiFmScoreDlg::OnBnClickedLoopB() { m_ui.transportMode = 3; }
void CSasamiFmScoreDlg::OnBnClickedLoopClr()
{
	m_ui.loopATick = -1;
	m_ui.loopBTick = -1;
	InvalidateRect(m_bodyRc, FALSE);
}
void CSasamiFmScoreDlg::OnBnClickedShowAll()
{
	m_ui.showCh32 ^= 1;
	m_btnShowAll.SetWindowText(m_ui.showCh32 ? L"16ch" : L"32ch");
	UpdateScrollBars();
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiFmScoreDlg::PumpPreviewTick()
{
	if (!m_ui.previewActive && !ScStaffPreviewIsRunning()) return;
	if (ScStaffSyncPreviewPlayheadEx(&m_ui, m_doc.tempoT, m_doc.ev, m_doc.evCount)) {
		const int sx = m_ui.scrollX;
		const int sy = m_ui.scrollY;
		ApplyFollowScroll();
		if (m_ui.scrollX != sx || m_ui.scrollY != sy)
			UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		if (m_ui.showRollSplit) InvalidateRect(m_rollRc, FALSE);
	}
	if (ScStaffPreviewFinished(&m_ui)) {
		KillTimer(1);
		KillTimer(kScFmPreviewTimer);
		SetPreviewBtn(0);
	}
}

void CSasamiFmScoreDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == 1 || nIDEvent == kScFmPreviewTimer) {
		if (ScStaffSyncPreviewPlayheadEx(&m_ui, m_doc.tempoT, m_doc.ev, m_doc.evCount)) {
			const int sx = m_ui.scrollX;
			const int sy = m_ui.scrollY;
			ApplyFollowScroll();
			if (m_ui.scrollX != sx || m_ui.scrollY != sy)
				UpdateScrollBars();
			InvalidateRect(m_bodyRc, FALSE);
			if (m_ui.showRollSplit) InvalidateRect(m_rollRc, FALSE);
		}
		if (ScStaffPreviewFinished(&m_ui)) {
			KillTimer(1);
			KillTimer(kScFmPreviewTimer);
			SetPreviewBtn(0);
		}
		return;
	}
	if (nIDEvent == kScFmMetroTimer) {
		if (m_midiIn.recording && m_midiIn.metroOn) {
			int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
			int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
			ScStaffMeterAtTick(m_doc.ev, m_doc.evCount, m_ui.playheadTick, mn, md, &mn, &md);
			ScScoreMidiInMetroTick(&m_midiIn, m_metroBeat);
			m_metroBeat = (m_metroBeat + 1) % max(1, mn);
			m_ui.playheadTick = ScScoreMidiInNowTick(&m_midiIn, SC_PPQN);
			m_ui.markerTick = m_ui.playheadTick;
			ApplyFollowScroll();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (nIDEvent == 9125) {
		KillTimer(9125);
		CSasamiNotePaletteDlg::OpenComposerPalettes(this);
		return;
	}
	CCustomBlurDialogExBase::OnTimer(nIDEvent);
}

LRESULT CSasamiFmScoreDlg::OnNoteProps(WPARAM w, LPARAM)
{
	if (w == 1) {
		SyncPropFromSel();
		InvalidateRect(m_bodyRc, FALSE);
	} else if (w == 3) {
		OpenVoiceEditor();
	}
	return 0;
}

void CSasamiFmScoreDlg::OnBnClickedHelp() { CSasamiCmdHelpDlg::Show(this, CSasamiCmdHelpDlg::kTabScore2); }

struct FmMidEv {
	uint32_t tick;
	uint8_t ord;
	uint8_t ch;
	uint8_t note;
	uint8_t vel;
	uint8_t isTempo;
	uint16_t bpm;
};

static int FmMidEvCmp(const void* a, const void* b)
{
	const FmMidEv* x = (const FmMidEv*)a;
	const FmMidEv* y = (const FmMidEv*)b;
	if (x->tick < y->tick) return -1;
	if (x->tick > y->tick) return 1;
	if (x->ord < y->ord) return -1;
	if (x->ord > y->ord) return 1;
	return 0;
}

static int FmSmfVlq(uint8_t* d, uint32_t value)
{
	uint8_t b[4];
	b[0] = (uint8_t)(value & 0x7F);
	int n = 1;
	value >>= 7;
	while (value && n < 4) {
		b[n++] = (uint8_t)((value & 0x7F) | 0x80);
		value >>= 7;
	}
	for (int i = 0; i < n; i++)
		d[i] = b[n - 1 - i];
	return n;
}

static int FmSmfPut(uint8_t* d, uint32_t cap, uint32_t* n, const uint8_t* s, uint32_t sn)
{
	if (*n + sn > cap) return 0;
	memcpy(d + *n, s, sn);
	*n += sn;
	return 1;
}

void CSasamiFmScoreDlg::ImportStandardMidi(const wchar_t* pathOpt)
{
	CString path;
	if (pathOpt && pathOpt[0])
		path = pathOpt;
	else {
		CFileDialog dlg(TRUE, L"mid", NULL, OFN_FILEMUSTEXIST,
			L"Standard MIDI (*.mid;*.midi;*.smf)|*.mid;*.midi;*.smf|All|*.*||", this);
		if (dlg.DoModal() != IDOK) return;
		path = dlg.GetPathName();
	}
	ScFmDoc* tmp = (ScFmDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScFmDoc));
	if (!tmp) return;
	int dropped = 0;
	if (!ScFmDocFromSmfFile(tmp, path, &dropped)) {
		ScFmDocClear(tmp);
		HeapFree(GetProcessHeap(), 0, tmp);
		m_status.SetWindowText(LL14(L"標準MIDIを読めませんでした", L"Could not read standard MIDI",
			L"Lecture MIDI impossible", L"Lettura MIDI non riuscita", L"No se pudo leer el MIDI",
			L"표준 MIDI를 읽지 못했습니다", L"无法读取标准MIDI", L"تعذر قراءة MIDI", L"Не удалось прочитать MIDI",
			L"MIDI konnte nicht gelesen werden", L"Falha ao ler o MIDI", L"MIDI lezen mislukt",
			L"Nie udało się odczytać MIDI", L"Standart MIDI okunamadı"));
		return;
	}
	LoadFromDoc(*tmp);
	ScFmDocClear(tmp);
	HeapFree(GetProcessHeap(), 0, tmp);
	PushDocToText();
	PersistSession();
	CString st;
	st.Format(LL14(
		L"FMへ変換しました。音色は gs.wopn、足りないパートは捨てました（%d音）",
		L"Converted to FM. Tones from gs.wopn; extra parts dropped (%d notes)",
		L"Converti en FM. Timbres gs.wopn; parties en trop écartées (%d notes)",
		L"Convertito in FM. Timbri da gs.wopn; parti extra scartate (%d note)",
		L"Convertido a FM. Timbres de gs.wopn; partes de más omitidas (%d notas)",
		L"FM으로 변환했습니다. 음색은 gs.wopn, 넘치는 파트는 버렸습니다 (%d음)",
		L"已转为FM。音色来自 gs.wopn，放不下的声部已丢弃（%d 音）",
		L"حُوّل إلى FM. الطابع من gs.wopn، وأُسقط الزائد (%d)",
		L"Переведено в FM. Тембры из gs.wopn, лишнее отброшено (%d)",
		L"Nach FM gewandelt. Klänge aus gs.wopn, Rest verworfen (%d Noten)",
		L"Convertido para FM. Timbres de gs.wopn; o resto foi omitido (%d notas)",
		L"Omgezet naar FM. Klanken uit gs.wopn, de rest weg (%d noten)",
		L"Zamieniono na FM. Barwy z gs.wopn, reszta pominięta (%d nut)",
		L"FM'e çevrildi. Tınılar gs.wopn, sığmayanlar atıldı (%d nota)"), dropped);
	m_status.SetWindowText(st);
}

void CSasamiFmScoreDlg::ExportStandardMidi()
{
	const int nEv = m_doc.evCount;
	if (nEv <= 0) {
		m_status.SetWindowText(LL14(L"書き出す音符がありません", L"No notes to export",
			L"Aucune note", L"Nessuna nota", L"No hay notas", L"내보낼 음표 없음", L"没有可导出的音符",
			L"لا توجد نغمات", L"Нет нот", L"Keine Noten", L"Sem notas", L"Geen noten", L"Brak nut", L"Nota yok"));
		return;
	}
	FmMidEv* ev = (FmMidEv*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(FmMidEv) * (size_t)nEv * 2u + 8u);
	if (!ev) return;
	int n = 0;
	const int capEv = nEv * 2 + 4;
	uint8_t lastVol[16];
	for (int i = 0; i < 16; i++) lastVol[i] = 100;
	for (int i = 0; i < nEv; i++) {
		const ScEvent& e = m_doc.ev[i];
		if (e.kind == SC_EV_FM_VOL && e.ch < 16) {
			int v = (e.b == 1) ? ((int)e.a * 8) : (127 - (int)e.a);
			if (v < 1) v = 1;
			if (v > 127) v = 127;
			lastVol[e.ch] = (uint8_t)v;
		}
		if (e.kind == SC_EV_FM_TEMPO && n < capEv) {
			int t = e.a | (e.b << 8);
			int bpm = (t > 0) ? (int)((13000.0 * 120.0) / (double)t + 0.5) : 120;
			if (bpm < 20) bpm = 20;
			if (bpm > 400) bpm = 400;
			ev[n].tick = e.tick;
			ev[n].ord = 0;
			ev[n].isTempo = 1;
			ev[n].bpm = (uint16_t)bpm;
			n++;
		}
		if ((e.kind == SC_EV_FM_NOTE || e.kind == SC_EV_FM_LEGATO) && n + 1 < capEv) {
			const int oct = (e.a >> 4) & 15;
			const int sc = e.a & 15;
			if (sc > 11) continue;
			int midi = (oct + 1) * 12 + sc;
			if (midi < 0) midi = 0;
			if (midi > 127) midi = 127;
			const uint8_t ch = (uint8_t)(e.ch & 15);
			uint32_t dur = e.dur ? e.dur : (uint32_t)(SC_PPQN / 4);
			if (dur < 1) dur = 1;
			ev[n].tick = e.tick;
			ev[n].ord = 2;
			ev[n].ch = ch;
			ev[n].note = (uint8_t)midi;
			ev[n].vel = lastVol[ch];
			n++;
			ev[n].tick = e.tick + dur;
			ev[n].ord = 1;
			ev[n].ch = ch;
			ev[n].note = (uint8_t)midi;
			n++;
		}
	}
	if (n <= 0) {
		HeapFree(GetProcessHeap(), 0, ev);
		m_status.SetWindowText(LL14(L"書き出す音符がありません", L"No notes to export",
			L"Aucune note", L"Nessuna nota", L"No hay notas", L"내보낼 음표 없음", L"没有可导出的音符",
			L"لا توجد نغمات", L"Нет нот", L"Keine Noten", L"Sem notas", L"Geen noten", L"Brak nut", L"Nota yok"));
		return;
	}
	qsort(ev, (size_t)n, sizeof(FmMidEv), FmMidEvCmp);

	wchar_t dest[MAX_PATH];
	wcscpy_s(dest, L"score.mid");
	OPENFILENAMEW ofn;
	ZeroMemory(&ofn, sizeof(ofn));
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = GetSafeHwnd();
	ofn.lpstrFilter = L"Standard MIDI (*.mid)\0*.mid\0\0";
	ofn.lpstrFile = dest;
	ofn.nMaxFile = MAX_PATH;
	ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
	ofn.lpstrDefExt = L"mid";
	if (!GetSaveFileNameW(&ofn)) {
		HeapFree(GetProcessHeap(), 0, ev);
		return;
	}

	const uint32_t cap = (uint32_t)n * 16u + 64u;
	uint8_t* body = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, cap);
	if (!body) {
		HeapFree(GetProcessHeap(), 0, ev);
		return;
	}
	uint32_t bn = 0;
	int ok = 1;
	uint32_t last = 0;
	int haveTempo = 0;
	for (int i = 0; i < n; i++) if (ev[i].isTempo) { haveTempo = 1; break; }
	if (!haveTempo) {
		uint8_t tmeta[8];
		int vn = FmSmfVlq(tmeta, 0);
		tmeta[vn++] = 0xFF; tmeta[vn++] = 0x51; tmeta[vn++] = 0x03;
		const uint32_t us = 500000;
		tmeta[vn++] = (uint8_t)(us >> 16);
		tmeta[vn++] = (uint8_t)(us >> 8);
		tmeta[vn++] = (uint8_t)us;
		ok = FmSmfPut(body, cap, &bn, tmeta, (uint32_t)vn);
	}
	for (int i = 0; ok && i < n; i++) {
		uint8_t pkt[12];
		const uint32_t dt = (ev[i].tick >= last) ? (ev[i].tick - last) : 0;
		last = ev[i].tick;
		int pn = FmSmfVlq(pkt, dt);
		if (ev[i].isTempo) {
			int bpm = ev[i].bpm ? ev[i].bpm : 120;
			uint32_t us = 60000000u / (uint32_t)bpm;
			pkt[pn++] = 0xFF; pkt[pn++] = 0x51; pkt[pn++] = 0x03;
			pkt[pn++] = (uint8_t)(us >> 16);
			pkt[pn++] = (uint8_t)(us >> 8);
			pkt[pn++] = (uint8_t)us;
		} else if (ev[i].ord == 2) {
			pkt[pn++] = (uint8_t)(0x90 | (ev[i].ch & 15));
			pkt[pn++] = ev[i].note;
			pkt[pn++] = ev[i].vel ? ev[i].vel : 100;
		} else {
			pkt[pn++] = (uint8_t)(0x80 | (ev[i].ch & 15));
			pkt[pn++] = ev[i].note;
			pkt[pn++] = 0;
		}
		ok = FmSmfPut(body, cap, &bn, pkt, (uint32_t)pn);
	}
	if (ok) {
		uint8_t end[4] = { 0x00, 0xFF, 0x2F, 0x00 };
		ok = FmSmfPut(body, cap, &bn, end, 4);
	}
	HeapFree(GetProcessHeap(), 0, ev);
	if (!ok) {
		HeapFree(GetProcessHeap(), 0, body);
		m_status.SetWindowText(LL14(L"書き込みに失敗しました", L"Write failed", L"Échec écriture", L"Scrittura non riuscita", L"Error al escribir",
			L"쓰기 실패", L"写入失败", L"فشل الكتابة", L"Ошибка записи", L"Schreiben fehlgeschlagen",
			L"Falha ao gravar", L"Schrijven mislukt", L"Zapis nieudany", L"Yazma başarısız"));
		return;
	}
	uint8_t hdr[22];
	memcpy(hdr, "MThd", 4);
	hdr[4] = 0; hdr[5] = 0; hdr[6] = 0; hdr[7] = 6;
	hdr[8] = 0; hdr[9] = 0; /* format 0 */
	hdr[10] = 0; hdr[11] = 1;
	hdr[12] = (uint8_t)((SC_PPQN >> 8) & 0xFF);
	hdr[13] = (uint8_t)(SC_PPQN & 0xFF);
	memcpy(hdr + 14, "MTrk", 4);
	hdr[18] = (uint8_t)(bn >> 24);
	hdr[19] = (uint8_t)(bn >> 16);
	hdr[20] = (uint8_t)(bn >> 8);
	hdr[21] = (uint8_t)bn;
	HANDLE hf = CreateFileW(dest, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hf == INVALID_HANDLE_VALUE) {
		HeapFree(GetProcessHeap(), 0, body);
		m_status.SetWindowText(LL14(L"書き込みに失敗しました", L"Write failed", L"Échec écriture", L"Scrittura non riuscita", L"Error al escribir",
			L"쓰기 실패", L"写入失败", L"فشل الكتابة", L"Ошибка записи", L"Schreiben fehlgeschlagen",
			L"Falha ao gravar", L"Schrijven mislukt", L"Zapis nieudany", L"Yazma başarısız"));
		return;
	}
	DWORD wr = 0;
	int wok = WriteFile(hf, hdr, 22, &wr, NULL) && wr == 22;
	if (wok) {
		wr = 0;
		wok = WriteFile(hf, body, bn, &wr, NULL) && wr == bn;
	}
	CloseHandle(hf);
	HeapFree(GetProcessHeap(), 0, body);
	if (!wok) {
		DeleteFileW(dest);
		m_status.SetWindowText(LL14(L"書き込みに失敗しました", L"Write failed", L"Échec écriture", L"Scrittura non riuscita", L"Error al escribir",
			L"쓰기 실패", L"写入失败", L"فشل الكتابة", L"Ошибка записи", L"Schreiben fehlgeschlagen",
			L"Falha ao gravar", L"Schrijven mislukt", L"Zapis nieudany", L"Yazma başarısız"));
		return;
	}
	m_status.SetWindowText(LL14(
		L"標準MIDIを書き出しました（FM音色はSMFに入らないのでピアノです）",
		L"Wrote standard MIDI (FM voices are not in SMF, so it plays as piano)",
		L"MIDI écrit (voix FM absentes du SMF, piano)",
		L"MIDI scritto (voci FM assenti dal SMF, piano)",
		L"MIDI escrito (voces FM no están en el SMF, piano)",
		L"표준 MIDI 저장 (FM 음색은 SMF에 없어 피아노)",
		L"已写出标准MIDI（FM音色不在SMF中，为钢琴）",
		L"كُتب MIDI (أصوات FM ليست في SMF، بيانو)",
		L"MIDI записан (FM-тембры не в SMF, пианино)",
		L"Standard-MIDI geschrieben (FM-Stimmen nicht im SMF, Klavier)",
		L"MIDI gravado (vozes FM fora do SMF, piano)",
		L"Standaard-MIDI geschreven (FM-klanken niet in SMF, piano)",
		L"Zapisano MIDI (barwy FM poza SMF, fortepian)",
		L"Standart MIDI yazıldı (FM tınıları SMF'de yok, piyano)"));
}

void CSasamiFmScoreDlg::OnBnClickedExport()
{
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH)) return;
	ScOpenAudioExport(this, path);
}

void CSasamiFmScoreDlg::OnContextMenu(CWnd* pWnd, CPoint point)
{
	CPoint client = point;
	ScreenToClient(&client);
	if (m_ui.tool == SC_TOOL_PENCIL || m_ui.tool == SC_TOOL_TEMPO) {
		int onNote = 0;
		if (m_gridRc.PtInRect(client)) {
			int hitTr = -1;
			if (ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, client, &hitTr) >= 0)
				onNote = 1;
		}
		if (!onNote && m_ui.showRollSplit && m_rollRc.PtInRect(client)) {
			if (ScPianoRollHitNote(&m_rollView, m_rollRc, m_doc.ev, m_doc.evCount, &m_ui, m_curCh, client) >= 0)
				onNote = 1;
		}
		if (!onNote) {
			ScStaffEnterSelectTool(&m_ui);
			UpdateNoteCursor();
			::SetCursor(::LoadCursor(NULL, IDC_ARROW));
			InvalidateRect(m_bodyRc, FALSE);
			return;
		}
	}
	/* 左トラック列 → 譜面五線の順で、右クリック位置のパートを取る */
	int tr = ScStaffHitTrack(m_trackRc, &m_ui, client);
	if (tr < 0) {
		int hitTr = -1;
		ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, client, &hitTr);
		if (hitTr >= 0)
			tr = hitTr;
		else if (ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, client, &hitTr) && hitTr >= 0)
			tr = hitTr;
	}
	int markEv = -1;
	int delMarks[16];
	int delN = 0;
	{
		int mtr = -1;
		const int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, client, &mtr);
		if (ctrl >= 0 && ctrl < m_doc.evCount) {
			const uint8_t k = m_doc.ev[ctrl].kind;
			if (ScStaffIsStaffMarkKind(k, 1) || k == SC_EV_FM_VOICE)
				markEv = ctrl;
			if (tr < 0 && mtr >= 0) tr = mtr;
		}
		delN = ScStaffCollectStaffMarksAt(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, client, delMarks, 16);
		if (delN > 0) {
			markEv = delMarks[delN - 1];
			if (tr < 0) tr = (int)m_doc.ev[markEv].ch;
		} else if (markEv < 0) {
			const int sm = ScStaffHitStaffMark(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 1, client, &mtr);
			if (sm >= 0 && sm < m_doc.evCount) {
				markEv = sm;
				if (tr < 0 && mtr >= 0) tr = mtr;
			}
		}
	}
	const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
	const int quant = ScStaffPlaceQuant(&m_ui);
	uint32_t atTick = m_ui.markerTick;
	if (m_gridRc.PtInRect(client) && client.x >= ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount))
		atTick = ScStaffXToTick(client.x, m_ui.scrollX, ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount), pxBeat, quant, &m_ui, m_doc.ev, m_doc.evCount);
	else if (markEv >= 0)
		atTick = m_doc.ev[markEv].tick;

	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	CCustomPopupMenu* play = menu.AddSubMenu(LL14(
		L"再生", L"Playback", L"Lecture", L"Riproduzione", L"Reproducción",
		L"재생", L"播放", L"تشغيل", L"Воспроизведение", L"Wiedergabe",
		L"Reprodução", L"Afspelen", L"Odtwarzanie", L"Çalma"),
		LL14(L"FM再生・範囲試聴・A-B繰り返し再生の設定", L"FM playback, range preview, and A-B repeat loop settings",
			L"Lecture FM, plage et boucle A-B", L"Riproduzione FM, intervallo e loop A-B", L"Reproducción FM, rango y bucle A-B", L"FM 재생·범위 시청·A-B 루프", L"FM 播放、范围试听与 A-B 循环", L"التشغيل والحلقة A-B", L"Воспроизведение FM и цикл A-B", L"FM-Wiedergabe & A-B-Schleife", L"Reprodução FM e loop A-B", L"FM afspelen en A-B-lus", L"Odtwarzanie FM i pętla A-B", L"FM çalma ve A-B döngüsü"));
	play->AddCommand(IDC_SASAMI_FM_PLAY, LL14(
		L"マーカーから再生\tSpace", L"Play from marker\tSpace", L"Lecture depuis le marqueur\tEspace", L"Play dal marcatore\tSpazio", L"Reproducir desde marcador\tEspacio",
		L"마커부터 재생\tSpace", L"从标记播放\tSpace", L"تشغيل من العلامة\tSpace", L"Играть с маркера\tSpace", L"Ab Markierung\tLeertaste",
		L"Tocar do marcador\tEspaço", L"Spelen vanaf markering\tSpatie", L"Odtwórz od znacznika\tSpacja", L"İşaretten çal\tSpace"),
		LL14(L"赤いマーカー位置からFM曲を再生（または停止）します", L"Play or stop FM song from the red marker", L"Lire/arrêter depuis le marqueur", L"Riproduci/ferma dal marcatore", L"Reproducir/detener", L"빨간 마커 위치부터 재생/정지", L"从红线标记处播放或停止", L"تشغيل من العلامة", L"Играть с красного маркера", L"Ab Markierung starten/stoppen", L"Tocar do marcador", L"Afspelen vanaf markering", L"Odtwórz od znacznika", L"İşaretten çal/dur"));
	play->AddCommand(9089, LL14(
		L"範囲をその場再生\tShift+Space", L"Preview range here\tShift+Space", L"Aperçu de la plage\tShift+Espace", L"Anteprima intervallo\tShift+Spazio", L"Vista previa del rango\tShift+Espacio",
		L"범위 즉시 재생\tShift+Space", L"就地试听范围\tShift+Space", L"معاينة النطاق\tShift+Space", L"Прослушать диапазон\tShift+Space", L"Bereich sofort anhören\tUmschalt+Leer",
		L"Prévia do intervalo\tShift+Espaço", L"Bereik direct beluisteren\tShift+Spatie", L"Odsłuchaj zakres\tShift+Spacja", L"Aralığı burada çal\tShift+Space"),
		LL14(L"選択中の範囲（無ければ現在の小節）だけを全パートですぐ聴きます", L"Audition selected range or current bar across all parts", L"Écouter seulement la sélection", L"Ascolta solo l'intervallo", L"Escuchar solo el rango", L"선택 범위나 현재 마디만 바로 듣기", L"仅试听选区或当前小节", L"معاينة النطاق", L"Прослушать выделение или такт", L"Nur Bereich anhören", L"Ouvir apenas seleção", L"Alleen selectie beluisteren", L"Odsłuchaj zakres", L"Sadece aralığı dinle"));
	play->AddSeparator();
	play->AddCommand(9025, LL14(
		L"再生ループAをここへ", L"Set preview loop A here", L"Boucle A d'aperçu ici", L"Loop A anteprima qui", L"Bucle A de vista aquí",
		L"미리듣기 루프 A 여기로", L"预览循环A到此处", L"حلقة A هنا", L"Превью A сюда", L"Vorschau-Schleife A hier",
		L"Loop A de prévia aqui", L"Voorbeeld-lus A hier", L"Podgląd pętli A tutaj", L"Önizleme döngü A buraya"),
		LL14(L"右クリックした位置を A-B 繰り返し再生の開始点（A）にします", L"Set clicked position as A-B repeat loop start (A)", L"Début boucle A ici", L"Inizio loop A qui", L"Inicio bucle A aquí", L"반복 시작점 A 설정", L"设为循环起点 A", L"بداية الحلقة A", L"Начало цикла A здесь", L"Schleifenstart A hier", L"Início loop A aqui", L"Lusbegin A hier", L"Początek pętli A tutaj", L"Döngü A'yı buraya koy"));
	play->AddCommand(9026, LL14(
		L"再生ループBをここへ", L"Set preview loop B here", L"Boucle B d'aperçu ici", L"Loop B anteprima qui", L"Bucle B de vista aquí",
		L"미리듣기 루프 B 여기로", L"预览循环B到此处", L"حلقة B هنا", L"Превью B сюда", L"Vorschau-Schleife B hier",
		L"Loop B de prévia aqui", L"Voorbeeld-lus B hier", L"Podgląd pętli B tutaj", L"Önizleme döngü B buraya"),
		LL14(L"右クリックした位置を A-B 繰り返し再生の終了点（B）にします", L"Set clicked position as A-B repeat loop end (B)", L"Fin boucle B ici", L"Fine loop B qui", L"Fin bucle B aquí", L"반복 끝점 B 설정", L"设为循环终点 B", L"نهاية الحلقة B", L"Конец цикла B здесь", L"Schleifenende B hier", L"Fim loop B aqui", L"Luseinde B hier", L"Koniec pętli B tutaj", L"Döngü B'yi buraya koy"));
	if (tr >= 0) {
		CCustomPopupMenu* part = menu.AddSubMenu(LL14(
			L"パート", L"Part", L"Partie", L"Parte", L"Parte",
			L"파트", L"声部", L"جزء", L"Партия", L"Part",
			L"Parte", L"Partij", L"Partia", L"Parti"),
			LL14(L"このFMパートの音色設定・ミュート・ソロを行います", L"Configure FM tone, mute, and solo for this part", L"Timbre FM, muet et solo", L"Timbro FM, muto e solo", L"Timbre FM, silenciar y solo", L"FM 음색·뮤트·솔로 설정", L"设置该声部的 FM 音色与静音/独奏", L"إعدادات صوت الجزء", L"Тембр FM, мьют и соло партии", L"FM-Klang, Mute & Solo", L"Timbre FM, mudo e solo", L"FM-klank, dempen en solo", L"Barwa FM, wyciszenie i solo", L"FM tını, sessiz ve solo"));
		part->AddCommand(9010, LL14(
			L"音色設定…", L"Tone settings…", L"Réglage du timbre…", L"Impostazioni timbro…", L"Ajustes de timbre…",
			L"음색 설정…", L"音色设置…", L"إعدادات الطابع…", L"Настройки тембра…", L"Klang-Einstellungen…",
			L"Ajustes de timbre…", L"Klankinstellingen…", L"Ustawienia barwy…", L"Tını ayarları…"),
			LL14(L"このパートのFM音色番号（@）や音色エディタを開いて設定します", L"Select FM tone program (@) or open voice editor for this part", L"Choisir le timbre FM de cette partie", L"Scegli timbro FM", L"Elegir timbre FM", L"이 파트의 FM 음색 설정", L"设置该声部的 FM 音色", L"إعداد طابع FM", L"Настроить тембр FM партии", L"FM-Klang für diesen Part wählen", L"Configurar timbre FM", L"FM-klank instellen", L"Ustaw barwę FM", L"FM tınısını ayarla"));
		part->AddSeparator();
		part->AddCommand(9001, m_ui.mute[tr]
			? CString(LL14(L"ミュート解除", L"Unmute", L"Réactiver", L"Riattiva", L"Activar", L"음소거 해제", L"取消静音", L"إلغاء كتم", L"Включить звук", L"Stummschaltung aus", L"Ativar som", L"Dempen uit", L"Włącz dźwięk", L"Sessizi aç"))
			: CString(LL14(L"ミュート", L"Mute", L"Muet", L"Muto", L"Silenciar", L"음소거", L"静音", L"كتم", L"Выкл. звук", L"Stumm", L"Mudo", L"Dempen", L"Wycisz", L"Sessiz")),
			LL14(L"このパートの音を一時的に消音／復活させます", L"Mute or unmute this part", L"Couper/activer cette partie", L"Silenzia/riattiva parte", L"Silenciar/activar parte", L"이 파트 음소거/해제", L"静音或恢复该声部", L"كتم/تشغيل الجزء", L"Отключить/включить партию", L"Part stumm/aktiv", L"Silenciar/ativar parte", L"Partij dempen/activeren", L"Wycisz/włącz partię", L"Partiyi sessize al/aç"));
		part->AddCommand(9002, m_ui.solo[tr]
			? CString(LL14(L"ソロ解除", L"Unsolo", L"Désolo", L"Togli solo", L"Quitar solo", L"솔로 해제", L"取消独奏", L"إلغاء منفرد", L"Снять соло", L"Solo aus", L"Tirar solo", L"Solo uit", L"Wyłącz solo", L"Soloyu kapat"))
			: CString(LL14(L"ソロ", L"Solo", L"Solo", L"Solo", L"Solo", L"솔로", L"独奏", L"منفرد", L"Соло", L"Solo", L"Solo", L"Solo", L"Solo", L"Solo")),
			LL14(L"このパートだけを単独で聴きます", L"Listen to this part alone", L"Écouter cette partie seule", L"Ascolta solo questa parte", L"Escuchar solo esta parte", L"이 파트만 단독 재생", L"仅独奏该声部", L"سماع هذا الجزء وحده", L"Слушать только эту партию", L"Nur diesen Part hören", L"Ouvir apenas esta parte", L"Alleen deze partij horen", L"Słuchaj tylko tej partii", L"Sadece bu partiyi dinle"));
		part->AddCommand(9071, m_ui.folded[tr]
			? CString(LL14(L"このチャンネルを開く", L"Expand this channel", L"Déplier ce canal", L"Espandi questo canale", L"Expandir este canal", L"이 채널 펼치기", L"展开此通道", L"توسيع القناة", L"Развернуть канал", L"Kanal aufklappen", L"Expandir este canal", L"Kanaal uitklappen", L"Rozwiń kanał", L"Kanalı aç"))
			: CString(LL14(L"このチャンネルを畳む", L"Collapse this channel", L"Replier ce canal", L"Comprimi questo canale", L"Plegar este canal", L"이 채널 접기", L"折叠此通道", L"طي القناة", L"Свернуть канал", L"Kanal einklappen", L"Recolher este canal", L"Kanaal inklappen", L"Zwiń kanał", L"Kanalı kapat")),
			LL14(L"五線と音色・制御・バンドをまとめて畳み、名前だけ残します。音は鳴ります", L"Collapse the staff and every lane to the name. Playback stays", L"Replier la portée. La lecture continue", L"Comprimi il rigo. La riproduzione resta", L"Plegar el pentagrama. El sonido sigue", L"보표와 레인을 접습니다. 재생은 유지", L"收起谱表和各行。播放保留", L"طي المدرج. التشغيل يبقى", L"Свернуть стан. Звук остаётся", L"Notensystem einklappen. Wiedergabe bleibt", L"Recolher a pauta. O som continua", L"Notenbalk inklappen. Geluid blijft", L"Zwiń pięciolinię. Dźwięk zostaje", L"Porteyi kapat. Ses sürer"));
		part->AddCommand(9072, LL14(L"音符のないチャンネルを畳む", L"Collapse channels with no notes", L"Replier les canaux sans notes", L"Comprimi i canali senza note", L"Plegar canales sin notas", L"음 없는 채널 접기", L"折叠没有音符的通道", L"طي القنوات بلا نغمات", L"Свернуть каналы без нот", L"Kanäle ohne Noten einklappen", L"Recolher canais sem notas", L"Kanalen zonder noten inklappen", L"Zwiń kanały bez nut", L"Notasız kanalları kapat"),
			LL14(L"音符が無いチャンネルだけを名前一行にします", L"Fold only channels that contain no notes", L"Replier seulement les canaux vides", L"Solo i canali senza note", L"Solo canales sin notas", L"음이 없는 채널만 접기", L"只折叠没有音符的通道", L"القنوات الفارغة فقط", L"Только каналы без нот", L"Nur Kanäle ohne Noten", L"Só canais sem notas", L"Alleen kanalen zonder noten", L"Tylko kanały bez nut", L"Yalnızca notasız kanallar"));
		part->AddCommand(9073, LL14(L"すべてのチャンネルを開く", L"Expand every channel", L"Déplier tous les canaux", L"Espandi tutti i canali", L"Expandir todos los canales", L"모든 채널 펼치기", L"展开全部通道", L"توسيع كل القنوات", L"Развернуть все каналы", L"Alle Kanäle aufklappen", L"Expandir todos os canais", L"Alle kanalen uitklappen", L"Rozwiń wszystkie kanały", L"Tüm kanalları aç"),
			LL14(L"畳んであるチャンネルをすべて五線まで開きます", L"Open every collapsed channel back to its staff", L"Tout déplier", L"Espandi tutto", L"Expandir todo", L"모두 펼치기", L"全部展开", L"توسيع الكل", L"Развернуть всё", L"Alles aufklappen", L"Expandir tudo", L"Alles uitklappen", L"Rozwiń wszystko", L"Tümünü aç"));
		part->AddCommand(9074, LL14(L"1・2・3・4・7・10 だけ開く", L"Show 1, 2, 3, 4, 7 and 10", L"Afficher 1, 2, 3, 4, 7 et 10", L"Mostra 1, 2, 3, 4, 7 e 10", L"Mostrar 1, 2, 3, 4, 7 y 10", L"1, 2, 3, 4, 7, 10만 펼치기", L"只展开 1、2、3、4、7、10", L"إظهار 1 و2 و3 و4 و7 و10", L"Показать 1, 2, 3, 4, 7 и 10", L"1, 2, 3, 4, 7 und 10 zeigen", L"Mostrar 1, 2, 3, 4, 7 e 10", L"Toon 1, 2, 3, 4, 7 en 10", L"Pokaż 1, 2, 3, 4, 7 i 10", L"1, 2, 3, 4, 7 ve 10'u göster"),
			LL14(L"FM1〜3、SSG1、リズム、FM6 だけ五線を出します。10 は FM6 です", L"Open FM1–3, SSG1, rhythm and FM6. Channel 10 is FM6", L"FM1–3, SSG1, rythme et FM6. 10 = FM6", L"FM1–3, SSG1, ritmo e FM6. 10 = FM6", L"FM1–3, SSG1, ritmo y FM6. 10 = FM6", L"FM1–3, SSG1, 리듬, FM6. 10은 FM6", L"只展开 FM1–3、SSG1、节奏和 FM6。10 是 FM6", L"FM1–3 وSSG1 والإيقاع وFM6. 10 = FM6", L"FM1–3, SSG1, ритм и FM6. 10 = FM6", L"FM1–3, SSG1, Rhythmus und FM6. 10 = FM6", L"FM1–3, SSG1, ritmo e FM6. 10 = FM6", L"FM1–3, SSG1, ritme en FM6. 10 = FM6", L"FM1–3, SSG1, rytm i FM6. 10 = FM6", L"FM1–3, SSG1, ritim ve FM6. 10 = FM6"));
		CCustomPopupMenu* mark = menu.AddSubMenu(LL14(
			L"マーク", L"Marks", L"Marques", L"Segni", L"Marcas",
			L"마크", L"标记", L"علامات", L"Знаки", L"Zeichen",
			L"Marcas", L"Markeringen", L"Znaki", L"İşaretler"),
			LL14(L"繰り返し記号（|: :|）や無限ループ用ジャンプ記号（Q / J）を配置します", L"Insert repeat loop marks (|: :|) and Q/J jump marks", L"Boucles et marques Q/J", L"Loop e segni Q/J", L"Bucles y marcas Q/J", L"반복·점프(Q/J) 마크 배치", L"插入反复记号与 Q/J 跳转标记", L"علامات التكرار والقفز", L"Знаки повтора и Q/J", L"Wiederholungen & Q/J-Marken", L"Loops e marcas Q/J", L"Herhalingen en Q/J", L"Pętle i znaki Q/J", L"Döngü ve Q/J işaretleri"));
		mark->AddCommand(9020, LL14(
			L"ループ開始 (|:n)…", L"Loop start (|:n)…", L"Début de boucle (|:n)…", L"Inizio loop (|:n)…", L"Inicio de bucle (|:n)…",
			L"루프 시작 (|:n)…", L"循环开始 (|:n)…", L"بداية الحلقة (|:n)…", L"Начало цикла (|:n)…", L"Schleifenstart (|:n)…",
			L"Início do loop (|:n)…", L"Lusbegin (|:n)…", L"Początek pętli (|:n)…", L"Döngü başlangıcı (|:n)…"),
			LL14(L"楽譜内の繰り返し開始記号 |: を置き、繰り返し回数を指定します", L"Place repeat loop start |: with repeat count", L"Début de répétition |:", L"Inizio ripetizione |:", L"Inicio repetición |:", L"반복 시작 기호 |: 배치", L"放置反复开始记号 |:", L"بداية التكرار |:", L"Начало повтора |:", L"Wiederholungsanfang |:", L"Início de repetição |:", L"Herhalingsbegin |:", L"Początek powtórzenia |:", L"Tekrar başlangıcı |:"));
		mark->AddCommand(9021, LL14(
			L"ループ終了 (:|)", L"Loop end (:|)", L"Fin de boucle (:|)", L"Fine loop (:|)", L"Fin de bucle (:|)",
			L"루프 끝 (:|)", L"循环结束 (:|)", L"نهاية الحلقة (:|)", L"Конец цикла (:|)", L"Schleifenende (:|)",
			L"Fim do loop (:|)", L"Luseinde (:|)", L"Koniec pętli (:|)", L"Döngü sonu (:|)"),
			LL14(L"楽譜内の繰り返し終了記号 :| を置きます", L"Place repeat loop end :|", L"Fin de répétition :|", L"Fine ripetizione :|", L"Fin repetición :|", L"반복 끝 기호 :| 배치", L"放置反复结束记号 :|", L"نهاية التكرار :|", L"Конец повтора :|", L"Wiederholungsende :|", L"Fim de repetição :|", L"Herhalingseinde :|", L"Koniec powtórzenia :|", L"Tekrar sonu :|"));
		if (markEv >= 0 && markEv < m_doc.evCount && m_doc.ev[markEv].kind == SC_EV_FM_LOOP_START) {
			mark->AddCommand(9029, LL14(
				L"ループ回数を変更…", L"Change loop count…", L"Changer le nombre…", L"Cambia ripetizioni…", L"Cambiar repeticiones…",
				L"루프 횟수 변경…", L"更改循环次数…", L"تغيير العدد…", L"Изменить число…", L"Wiederholungen ändern…",
				L"Alterar contagem…", L"Herhalingen wijzigen…", L"Zmień liczbę…", L"Tekrar sayısını değiştir…"),
				LL14(L"この繰り返し記号の再生回数を変更します", L"Change repeat count of this loop mark", L"Modifier les répétitions", L"Modifica ripetizioni", L"Editar repeticiones", L"반복 횟수 수정", L"修改反复次数", L"تغيير العدد", L"Изменить число повторов", L"Wiederholungszahl ändern", L"Alterar contagem", L"Herhalingen wijzigen", L"Zmień liczbę powtórzeń", L"Tekrar sayısını düzenle"));
		}
		mark->AddCommand(9022, LL14(
			L"Qマーク（ジャンプ着地）", L"Q mark (jump land)", L"Marque Q (atterrissage)", L"Segno Q (atterraggio)", L"Marca Q (aterrizaje)",
			L"Q 마크 (점프 착지)", L"Q标记（跳转着陆）", L"علامة Q", L"Метка Q", L"Q-Marke (Sprungziel)",
			L"Marca Q (pouso)", L"Q-markering", L"Znacznik Q", L"Q işareti"),
			LL14(L"ゲームBGMの無限ループ戻り先（Q位置）を設定します", L"Set BGM infinite loop return target (Q)", L"Point de retour Q", L"Punto di ritorno Q", L"Punto de retorno Q", L"무한 루프 돌아올 위치(Q)", L"设置 BGM 循环返回点（Q）", L"نقطة عودة الحلقة Q", L"Точка возврата цикла Q", L"Rücksprungziel Q", L"Ponto de retorno Q", L"Terugkeerpunt Q", L"Punkt powrotu Q", L"Dönüş noktası Q"));
		mark->AddCommand(9023, LL14(
			L"Jジャンプ", L"J jump", L"Saut J", L"Salto J", L"Salto J",
			L"J 점프", L"J跳转", L"قفزة J", L"Прыжок J", L"J-Sprung",
			L"Salto J", L"J-sprong", L"Skok J", L"J atlayışı"),
			LL14(L"ここへ到達したら Q マークへ戻ってループ再生し続けます", L"Jump back to Q mark when playback reaches here", L"Revenir à Q ici", L"Torna a Q qui", L"Volver a Q aquí", L"여기 도달 시 Q로 점프", L"播放到此处时跳回 Q 循环", L"العودة إلى Q", L"Переход обратно к Q", L"Hier zu Q zurückspringen", L"Voltar para Q", L"Terugspringen naar Q", L"Skocz do Q", L"Q işaretine dön"));
		CCustomPopupMenu* notate = menu.AddSubMenu(LL14(
			L"記譜", L"Notation", L"Notation", L"Notazione", L"Notación",
			L"기보", L"记谱", L"تدوين", L"Нотация", L"Notation",
			L"Notação", L"Notatie", L"Notacja", L"Yazım"),
			LL14(L"曲の調号・拍子・移調を設定します", L"Configure key signature, meter, and transpose", L"Armure, mesure et transposition", L"Armatura, misura e trasposizione", L"Armadura, compás y transposición", L"조표·박자·이조 설정", L"设置调号、拍号与移调", L"ضبط الدليل والإيقاع", L"Тональность, размер и транспонирование", L"Tonart, Takt & Transponieren", L"Armadura, compasso e transpor", L"Toonsoort, maat en transponeren", L"Tonacja, metrum i transpozycja", L"Armatür, ölçü ve transpoze"));
		notate->AddCommand(9037, LL14(L"調号…", L"Key signature…", L"Armature…", L"Armatura…", L"Armadura…",
			L"조표…", L"调号…", L"دليل…", L"Тональность…", L"Vorzeichen…", L"Armadura…", L"Toonsoort…", L"Tonacja…", L"Armatür…"),
			LL14(L"この位置以降の調号（♯/♭の数）を設定します", L"Set key signature from this position onward", L"Définir l'armure", L"Imposta armatura", L"Fijar armadura", L"조표 설정", L"设置调号", L"دليل المقام", L"Задать тональность", L"Vorzeichen setzen", L"Definir armadura", L"Toonsoort instellen", L"Ustaw tonację", L"Armatür ayarla"));
		notate->AddCommand(9040, LL14(L"拍子・移調…", L"Meter / transpose…", L"Mesure / transposition…", L"Misura / trasposizione…", L"Compás / transposición…",
			L"박자·이조…", L"拍号·移调…", L"إيقاع / نقل…", L"Размер / трансп.…", L"Takt / Transponieren…", L"Compasso / transpor…", L"Maat / transp.…", L"Metrum / transp.…", L"Ölçü / transp.…"),
			LL14(L"拍子（4/4・3/4等）や曲全体の移調を設定します", L"Change time signature or transpose notes", L"Mesure ou transposition", L"Misura o trasposizione", L"Compás o transposición", L"박자 변경 및 이조", L"修改拍号或移调", L"الإيقاع أو النقل", L"Размер или транспонирование", L"Taktart oder Transponieren", L"Compasso ou transpor", L"Maat of transponeren", L"Metrum lub transpozycja", L"Ölçü veya transpoze"));
		if (delN > 1) {
			for (int di = 0; di < delN; di++) {
				const int ei = delMarks[di];
				if (ei < 0 || ei >= m_doc.evCount) continue;
				const ScEvent& e = m_doc.ev[ei];
				const wchar_t* del = LL14(L"削除", L"Delete", L"Supprimer", L"Elimina", L"Eliminar", L"삭제", L"删除", L"حذف", L"Удалить", L"Löschen", L"Apagar", L"Verwijderen", L"Usuń", L"Sil");
				CString lab;
				if (e.kind == SC_EV_FM_LOOP_START)
					lab.Format(L"%s |:%u", del, (unsigned)(e.a ? e.a : 2));
				else if (e.kind == SC_EV_FM_LOOP_END)
					lab.Format(L"%s :|", del);
				else if (e.kind == SC_EV_OTTAVA)
					lab.Format(L"%s %s", del, ScStaffOttavaLabel((int)(int8_t)e.a));
				else if (e.kind == SC_EV_OTTAVA_END)
					lab.Format(L"%s loco", del);
				else if (e.kind == SC_EV_JUMP_MARK)
					lab.Format(L"%s Q", del);
				else if (e.kind == SC_EV_FM_JUMP)
					lab.Format(L"%s J", del);
				else
					lab.Format(L"%s #%d", del, di + 1);
				menu.AddCommand(9100 + di, lab, LL14(L"この位置に置かれた記号を削除します", L"Delete this mark at the clicked position", L"Supprimer cette marque", L"Elimina questo segno", L"Eliminar esta marca", L"이 마크 삭제", L"删除此处的标记", L"حذف هذه العلامة", L"Удалить метку", L"Dieses Zeichen löschen", L"Apagar marca", L"Markering wissen", L"Usuń znak", L"İşareti sil"));
			}
			menu.AddCommand(9120, LL14(
			L"重なっているマークをすべて削除", L"Delete all overlapping marks", L"Supprimer toutes les marques superposées", L"Elimina tutti i segni sovrapposti", L"Borrar todas las marcas superpuestas",
			L"겹친 마크 모두 삭제", L"删除所有重叠标记", L"حذف كل العلامات المتداخلة", L"Удалить все совпадающие знаки", L"Alle überlappenden Zeichen löschen",
			L"Apagar todas as marcas sobrepostas", L"Alle overlappende markeringen wissen", L"Usuń wszystkie nachodzące znaki", L"Çakışan tüm işaretleri sil"),
			LL14(L"この位置に重なっている記号を一括削除します", L"Remove all stacked marks at this tick", L"Supprimer toutes les marques ici", L"Elimina tutti i segni qui", L"Borrar todas las marcas aquí", L"겹친 마크 모두 삭제", L"删除此处全部重叠标记", L"حذف جميع العلامات هنا", L"Удалить все знаки в этой точке", L"Alle Zeichen hier entfernen", L"Remover todas as marcas", L"Alle markeringen hier wissen", L"Usuń wszystkie znaki tutaj", L"Buradaki tüm işaretleri sil"));
		} else if (markEv >= 0) {
			menu.AddCommand(9024, LL14(
				L"このマークを削除", L"Delete this mark", L"Supprimer cette marque", L"Elimina questo segno", L"Eliminar esta marca",
				L"이 마크 삭제", L"删除此标记", L"حذف هذه العلامة", L"Удалить метку", L"Marke löschen",
				L"Excluir esta marca", L"Markering verwijderen", L"Usuń znacznik", L"Bu işareti sil"),
				LL14(L"右クリックしたマークを削除します", L"Remove the clicked mark", L"Supprimer la marque", L"Elimina il segno", L"Borrar marca", L"클릭한 마크 삭제", L"删除点击的标记", L"حذف العلامة", L"Удалить метку", L"Marke entfernen", L"Remover marca", L"Markering verwijderen", L"Usuń znak", L"İşareti sil"));
		}
		menu.AddSeparator();
	}
	menu.AddCommand(9130, LL14(
		L"装飾音・ストラム（じゃらん／前打音／グリッサンド）…", L"Ornaments & Strum (Grace / Gliss / Roll)…", L"Ornements & Strum…", L"Abbellimenti & Strum…", L"Adornos y Strum…",
		L"장식음·스트럼 (전타음/글리산도)…", L"装饰音与扫弦（前打音/滑音/颤音）…", L"زخرفة وسترام…", L"Украшения и струм…", L"Verzierungen & Strum…",
		L"Ornamentos e Strum…", L"Versieringen & Strum…", L"Ozdobniki i Strum…", L"Süslemeler ve Strum…"),
		LL14(L"単音・和音・選択範囲に、じゃらん・前打音・複前打音・グリッサンド・モルデント・トリル・ターンを適用します", L"Apply strum, grace notes, glissando, mordent, trill, turn, or chord roll", L"Ornements et strum", L"Abbellimenti e strum", L"Adornos y strum", L"단음/화음에 장식음/스트럼 적용", L"应用装饰音或扫弦", L"تطبيق الزخرفة والسترام", L"Применить украшения / струм", L"Verzierungen / Strum anwenden", L"Aplicar ornamentos / strum", L"Versiering / strum toepassen", L"Zastosuj ozdobniki / strum", L"Süsleme / strum uygula"));
	if (m_ui.selRangeValid || m_ui.nSel > 0 || m_ui.selEv >= 0) {
		menu.AddCommand(9060, LL14(
			L"範囲に空白を挿入（後ろずらし）\tCtrl+Shift+I", L"Insert blank in range (shift later)\tCtrl+Shift+I", L"Insérer vide (décaler)\tCtrl+Shift+I", L"Inserisci vuoto (sposta)\tCtrl+Shift+I", L"Insertar vacío (desplazar)\tCtrl+Shift+I",
			L"범위에 빈 구간 삽입 (뒤로 밀기)\tCtrl+Shift+I", L"在范围内插入空白（后移）\tCtrl+Shift+I", L"إدراج فراغ\tCtrl+Shift+I", L"Вставить пустоту\tCtrl+Shift+I", L"Leerraum einfügen (nach rechts)\tCtrl+Shift+I",
			L"Inserir vazio (deslocar)\tCtrl+Shift+I", L"Leeg invoegen (opschuiven)\tCtrl+Shift+I", L"Wstaw pustkę (przesuń)\tCtrl+Shift+I", L"Boş ekle (kaydır)\tCtrl+Shift+I"),
			LL14(L"選択した長さぶんの空白を挿入し、それ以降の音符を後ろへずらします", L"Insert empty space of the selected length and push following notes right", L"Insérer vide et décaler", L"Inserisci spazio e sposta", L"Insertar vacío y desplazar", L"빈 구간을 넣고 뒤 음표를 밉니다", L"插入空白并将后续音符后移", L"إدراج فراغ وإزاحة الباقي", L"Вставить пустоту и сдвинуть остальное", L"Leerraum einfügen", L"Inserir espaço e deslocar", L"Ruimte invoegen", L"Wstaw przerwę", L"Boşluk ekle"));
	}
	menu.AddSeparator();
	CCustomPopupMenu* ioMenu = menu.AddSubMenu(LL14(
		L"ファイル・書き出し", L"File & Export", L"Fichier & Export", L"File ed Esporta", L"Archivo y Exportar",
		L"파일·내보내기", L"文件与导出", L"ملف وتصدير", L"Файл и экспорт", L"Datei & Export",
		L"Arquivo e Exportar", L"Bestand & Export", L"Plik i Eksport", L"Dosya ve Dışa Aktar"),
		LL14(L"音声ファイル書き出し・標準MIDIファイル(.mid)の読み込み/書き出し", L"Audio export and standard MIDI (.mid) import/export", L"Export audio et import/export MIDI", L"Esporta audio e MIDI", L"Exportar audio y MIDI", L"오디오 내보내기·표준 MIDI 입출력", L"音频导出与标准 MIDI 导入导出", L"تصدير الصوت و MIDI", L"Экспорт аудио и MIDI", L"Audio- & MIDI-Export", L"Exportar áudio e MIDI", L"Audio- en MIDI-export", L"Eksport audio i MIDI", L"Ses ve MIDI dışa aktarma"));
	ioMenu->AddCommand(IDC_SASAMI_FM_EXPORT, LL14(
		L"音声書き出し…", L"Audio export…", L"Export audio…", L"Esporta audio…", L"Exportar audio…",
		L"오디오 내보내기…", L"导出音频…", L"تصدير صوت…", L"Экспорт аудио…", L"Audio exportieren…",
		L"Exportar áudio…", L"Audio exporteren…", L"Eksport audio…", L"Ses dışa aktar…"),
		LL14(L"このFM曲を WAV / MP3 / FLAC などの音声ファイルに書き出します", L"Render and export FM song as an audio file", L"Exporter en fichier audio", L"Esporta come audio", L"Exportar como audio", L"WAV/MP3 등 오디오 파일로 저장", L"渲染并导出为音频文件", L"تصدير كملف صوتي", L"Сохранить как аудиофайл", L"Als Audiodatei exportieren", L"Exportar como áudio", L"Opslaan als audio", L"Zapisz jako audio", L"Ses dosyası olarak kaydet"));
	ioMenu->AddCommand(9087, LL14(
		L"標準MIDIから取り込む…", L"Import standard MIDI…", L"Importer un MIDI standard…", L"Importa MIDI standard…", L"Importar MIDI estándar…",
		L"표준 MIDI 가져오기…", L"导入标准MIDI…", L"استيراد MIDI قياسي…", L"Импорт стандартного MIDI…", L"Standard-MIDI importieren…",
		L"Importar MIDI padrão…", L"Standaard-MIDI importeren…", L"Importuj standardowe MIDI…", L"Standart MIDI içe aktar…"),
		LL14(L"標準MIDI(.mid)ファイルをFM譜面へ読み込みます", L"Import a standard .mid file into the FM score", L"Importer un fichier .mid", L"Importa file .mid", L"Importar archivo .mid", L"표준 .mid 파일을 FM 악보로 불러오기", L"将标准 .mid 文件导入 FM 谱面", L"استيراد ملف .mid", L"Загрузить .mid в FM-партитуру", L"Standard-.mid laden", L"Importar arquivo .mid", L"Standaard .mid importeren", L"Importuj plik .mid", L"Standart .mid yükle"));
	ioMenu->AddCommand(9088, LL14(
		L"標準MIDIに書き出す…", L"Export standard MIDI…", L"Exporter MIDI standard…", L"Esporta MIDI standard…", L"Exportar MIDI estándar…",
		L"표준 MIDI로 내보내기…", L"导出标准MIDI…", L"تصدير MIDI قياسي…", L"Экспорт стандартного MIDI…", L"Standard-MIDI exportieren…",
		L"Exportar MIDI padrão…", L"Standaard-MIDI exporteren…", L"Eksportuj standardowe MIDI…", L"Standart MIDI dışa aktar…"),
		LL14(L"このFM譜面を他のDAWでも開ける標準MIDI(.mid)ファイルとして書き出します", L"Export this FM score as a standard .mid file", L"Exporter en .mid standard", L"Esporta .mid standard", L"Exportar .mid estándar", L"표준 .mid 파일로 내보내기", L"导出为标准 .mid 文件", L"تصدير كملف .mid", L"Экспорт в стандартный .mid", L"Als Standard-.mid exportieren", L"Exportar como .mid", L"Exporteren als .mid", L"Eksportuj jako .mid", L"Standart .mid dışa aktar"));
	menu.AddCommand(IDC_SASAMI_FM_HELP, LL14(
		L"ヘルプ", L"Help", L"Aide", L"Guida", L"Ayuda",
		L"도움말", L"帮助", L"مساعدة", L"Справка", L"Hilfe",
		L"Ajuda", L"Help", L"Pomoc", L"Yardım"),
		LL14(L"FM譜面の操作ガイドとMMLコマンド説明を開きます", L"Open FM score user guide and MML command reference", L"Ouvrir l'aide FM", L"Apri guida FM", L"Abrir ayuda FM", L"FM 악보 도움말 열기", L"打开 FM 操作指南", L"فتح دليل FM", L"Открыть справку FM", L"FM-Hilfe öffnen", L"Abrir ajuda FM", L"FM-hulp openen", L"Otwórz pomoc FM", L"FM yardımını aç"));
	const UINT cmd = menu.Track(point, this);
	if (cmd == 9087) {
		ImportStandardMidi(NULL);
		return;
	}
	if (cmd == 9088) {
		ExportStandardMidi();
		return;
	}
	if (cmd == 9089) {
		PreviewRangeInstant();
		return;
	}
	auto afterMark = [&](uint8_t kind) {
		m_ui.visible[tr] = 1;
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		RefreshToneLabels();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)tr, kind);
		if (!m_ui.markStack && !still)
			st.Format(L"FM ch %d mark removed @ tick %u", tr + 1, (unsigned)atTick);
		else
			st.Format(L"FM ch %d mark @ tick %u", tr + 1, (unsigned)atTick);
		m_status.SetWindowText(st);
	};
	if (tr >= 0 && cmd == 9010) {
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[tr] = 1;
		OpenVoiceEditor();
	}
	else if (tr >= 0 && cmd == 9020) {
		if (!m_ui.markStack
			&& ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)tr, SC_EV_FM_LOOP_START)) {
			if (ScFmAddLoopStart(&m_doc, atTick, tr, 2, 0)) afterMark(SC_EV_FM_LOOP_START);
		} else {
			int n = 2;
			if (CSasamiSimpleInputDlg::AskNumber(this, L"ループ開始 |:",
				L"繰り返し回数 (1–99)", 2, 1, 99, &n) == IDOK) {
				if (ScFmAddLoopStart(&m_doc, atTick, tr, n, m_ui.markStack)) afterMark(SC_EV_FM_LOOP_START);
			}
		}
	}
	else if (tr >= 0 && cmd == 9021) {
		if (ScFmAddLoopEnd(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_FM_LOOP_END);
	}
	else if (cmd == 9029 && markEv >= 0 && markEv < m_doc.evCount
		&& m_doc.ev[markEv].kind == SC_EV_FM_LOOP_START) {
		int n = m_doc.ev[markEv].a ? (int)m_doc.ev[markEv].a : 2;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"ループ回数",
			L"繰り返し回数 (1–99)", n, 1, 99, &n) == IDOK) {
			m_doc.ev[markEv].a = (uint8_t)n;
			InvalidateRect(m_bodyRc, FALSE);
		}
	}
	else if (tr >= 0 && cmd == 9022) {
		if (ScFmAddJumpMark(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_JUMP_MARK);
	}
	else if (tr >= 0 && cmd == 9023) {
		if (ScFmAddJump(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_FM_JUMP);
	}
	else if (cmd == 9024 && markEv >= 0 && markEv < m_doc.evCount) {
		for (int j = markEv; j + 1 < m_doc.evCount; j++)
			m_doc.ev[j] = m_doc.ev[j + 1];
		m_doc.evCount--;
		if (m_ui.selEv == markEv) m_ui.selEv = -1;
		else if (m_ui.selEv > markEv) m_ui.selEv--;
		RefreshToneLabels();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd >= 9100 && cmd < 9100 + delN) {
		const int ei = delMarks[cmd - 9100];
		if (ei >= 0 && ei < m_doc.evCount) {
			for (int j = ei; j + 1 < m_doc.evCount; j++)
				m_doc.ev[j] = m_doc.ev[j + 1];
			m_doc.evCount--;
			if (m_ui.selEv == ei) m_ui.selEv = -1;
			else if (m_ui.selEv > ei) m_ui.selEv--;
			RefreshToneLabels();
			InvalidateRect(m_bodyRc, FALSE);
		}
	}
	else if (cmd == 9120 && delN > 0) {
		int sorted[16];
		int sn = delN < 16 ? delN : 16;
		memcpy(sorted, delMarks, sizeof(int) * (size_t)sn);
		for (int a = 0; a < sn; a++)
			for (int b = a + 1; b < sn; b++)
				if (sorted[b] > sorted[a]) { int t = sorted[a]; sorted[a] = sorted[b]; sorted[b] = t; }
		for (int di = 0; di < sn; di++) {
			const int ei = sorted[di];
			if (ei < 0 || ei >= m_doc.evCount) continue;
			for (int j = ei; j + 1 < m_doc.evCount; j++)
				m_doc.ev[j] = m_doc.ev[j + 1];
			m_doc.evCount--;
			if (m_ui.selEv == ei) m_ui.selEv = -1;
			else if (m_ui.selEv > ei) m_ui.selEv--;
		}
		RefreshToneLabels();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9025) {
		m_ui.loopATick = (int)atTick;
		if (m_ui.loopBTick >= 0 && m_ui.loopBTick <= m_ui.loopATick)
			m_ui.loopBTick = -1;
		InvalidateRect(m_bodyRc, FALSE);
		RefreshBoundRoll();
	}
	else if (cmd == 9026) {
		m_ui.loopBTick = (int)atTick;
		if (m_ui.loopATick < 0) m_ui.loopATick = 0;
		if (m_ui.loopBTick <= m_ui.loopATick)
			m_ui.loopBTick = m_ui.loopATick + SC_PPQN * SC_MEASURE_BEATS;
		InvalidateRect(m_bodyRc, FALSE);
		RefreshBoundRoll();
	}
	else if (tr >= 0 && cmd == 9001) { m_ui.mute[tr] ^= 1; InvalidateRect(m_trackRc, FALSE); }
	else if (tr >= 0 && cmd == 9002) { m_ui.solo[tr] ^= 1; InvalidateRect(m_trackRc, FALSE); }
	else if (tr >= 0 && cmd == 9071) {
		ScStaffToggleFold(&m_ui, tr, -1);
		if (!m_ui.folded[tr]) m_ui.visible[tr] = 1;
		savedata.sasamiFmPartMask = ScStaffPackPartMask(&m_ui);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9072) {
		ScStaffFoldUnused(&m_ui, m_doc.ev, m_doc.evCount);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9073) {
		ScStaffSetAllFolded(&m_ui, 0);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9074) {
		ScStaffApplyDefaultOpen(&m_ui);
		savedata.sasamiFmPartMask = ScStaffPackPartMask(&m_ui);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9037) {
		int ks = m_ui.keySig;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"Key signature",
			L"sharps +1..+7 / flats -1..-7 / 0=C", m_ui.keySig, -7, 7, &ks) == IDOK) {
			m_ui.keySig = ks;
			InvalidateRect(m_bodyRc, FALSE);
		}
	}
	else if (cmd == 9040) {
		RunLayoutMenu(atTick, point);
	}
	else if (cmd == 9130) {
		if (m_ui.nSel < 1 && m_ui.selRangeValid && m_ui.selRangeT1 > m_ui.selRangeT0) {
			ScStaffSelClear(&m_ui);
			for (int i = 0; i < m_doc.evCount && m_ui.nSel < SC_SEL_MAX; i++) {
				const ScEvent& e = m_doc.ev[i];
				if (e.kind == SC_EV_FM_NOTE && e.tick >= m_ui.selRangeT0 && e.tick < m_ui.selRangeT1)
					ScStaffSelAdd(&m_ui, i);
			}
		}
		int nNotes = m_ui.nSel;
		if (nNotes < 1 && m_ui.selEv >= 0) nNotes = 1;
		if (nNotes < 1) {
			m_status.SetWindowText(LL14(
				L"装飾音・ストラムを適用する音符を1つ以上選んでください", L"Select at least 1 note or chord first", L"Sélectionnez au moins 1 note", L"Seleziona almeno 1 nota", L"Selecciona al menos 1 nota",
				L"적용할 음표를 1개 이상 선택하세요", L"请至少选择1个音符或和弦", L"اختر نغمة واحدة على الأقل", L"Выберите хотя бы 1 ноту", L"Mindestens 1 Note wählen",
				L"Selecione pelo menos 1 nota", L"Selecteer minstens 1 noot", L"Wybierz co najmniej 1 nutę", L"En az 1 nota seçin"));
		} else {
			uint32_t at = m_ui.markerTick;
			if (m_ui.nSel > 0 && m_ui.selList[0] >= 0 && m_ui.selList[0] < m_doc.evCount)
				at = m_doc.ev[m_ui.selList[0]].tick;
			else if (m_ui.selEv >= 0 && m_ui.selEv < m_doc.evCount)
				at = m_doc.ev[m_ui.selEv].tick;
			ScStrumOpt opt;
			if (CSasamiStrumDlg::Ask(this, ScStaffTempoBpmAt(m_doc.ev, m_doc.evCount, at), m_doc.ev, m_doc.evCount, &m_ui, &opt) == IDOK) {
				if (!ScStaffStrumSelected(m_doc.ev, &m_doc.evCount, SC_EV_MAX, &m_ui, &opt, 0)) {
					m_status.SetWindowText(LL14(
						L"対象となる和音／音符がありません（単音には前打音・グリッサンド・単音→じゃらん和音等を選んでください）", L"No matching target (for single notes choose Grace / Gliss / Chord Roll)", L"Aucune cible", L"Nessun obiettivo", L"Sin objetivo",
						L"적용할 대상이 없습니다", L"没有可应用的目标音符/和弦", L"لا يوجد هدف مطابق", L"Нет подходящих нот", L"Kein passendes Ziel",
						L"Sem alvo compatível", L"Geen passend doel", L"Brak pasującego celu", L"Uygun hedef yok"));
				} else {
					HistPush();
					ScStaffStrumSelected(m_doc.ev, &m_doc.evCount, SC_EV_MAX, &m_ui, &opt, 1);
					ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
					RefreshStrip();
					PushDocToText();
					RefreshBoundRoll();
					InvalidateRect(m_bodyRc, FALSE);
					m_status.SetWindowText(LL14(
						L"装飾音・ストラムを適用しました（元に戻すで復帰）", L"Ornament / Strum applied (Undo restores)", L"Ornement / Strum appliqué", L"Abbellimento / Strum applicato", L"Adorno / Strum aplicado",
						L"장식음·스트럼 적용 (실행 취소로 복귀)", L"已应用装饰音/扫弦（撤销可恢复）", L"تم تطبيق الزخرفة / السترام", L"Украшение / струм применено", L"Verzierung / Strum angewandt",
						L"Ornamento / Strum aplicado", L"Versiering / Strum toegepast", L"Ozdobnik / Strum zastosowany", L"Süsleme / Strum uygulandı"));
				}
			}
		}
	}
	else if (cmd == 9060) {
		HistPush();
		if (ScStaffInsertBlankRange(m_doc.ev, m_doc.evCount, &m_ui)) {
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(
				L"範囲に空白を挿入（後ろずらし）", L"Inserted blank (shifted later events)", L"Espace inséré", L"Inserito vuoto", L"Espacio insertado",
				L"빈 구간 삽입", L"已插入空白", L"أدرج فراغ", L"Вставлена пустота", L"Leerraum eingefügt", L"Vazio inserido", L"Leeg ingevoegd", L"Wstawiono pustkę", L"Boş eklendi"));
		}
	}
	else if (cmd) PostMessage(WM_COMMAND, cmd);
}

void CSasamiFmScoreDlg::PersistUiGeom()
{
	ScSaveWndGeom(this, &savedata.sasamiFmX, &savedata.sasamiFmY,
		&savedata.sasamiFmW, &savedata.sasamiFmH);
	savedata.sasamiFmPxBeat = m_ui.pxBeat;
	savedata.sasamiFmStaffScale = m_ui.staffScale;
	savedata.sasamiFmScrollX = m_ui.scrollX;
	savedata.sasamiFmScrollY = m_ui.scrollY;
	savedata.sasamiFmPartMask = ScStaffPackPartMask(&m_ui);
}

void CSasamiFmScoreDlg::RestoreUiGeom()
{
	if (savedata.sasamiFmPxBeat >= SC_PX_BEAT_MIN && savedata.sasamiFmPxBeat <= SC_PX_BEAT_MAX)
		m_ui.pxBeat = savedata.sasamiFmPxBeat;
	if (savedata.sasamiFmStaffScale >= SC_STAFF_SCALE_MIN && savedata.sasamiFmStaffScale <= SC_STAFF_SCALE_MAX)
		m_ui.staffScale = savedata.sasamiFmStaffScale;
	if (savedata.sasamiFmScrollX >= 0)
		m_ui.scrollX = savedata.sasamiFmScrollX;
	if (savedata.sasamiFmScrollY >= 0)
		m_ui.scrollY = savedata.sasamiFmScrollY;
	m_ui.markStack = savedata.sasamiMarkStack ? 1 : 0;
	if (!ScRestoreWndGeom(this, savedata.sasamiFmX, savedata.sasamiFmY,
		savedata.sasamiFmW, savedata.sasamiFmH, 720, 420))
		SetWindowPos(NULL, 0, 0, 1100, 720, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	LayoutChrome();
	UpdateScrollBars();
}

void CSasamiFmScoreDlg::OnClose()
{
	PersistSession();
	PushDocToText();
	PersistUiGeom();
	KillTimer(kScFmPreviewTimer);
	m_ui.previewActive = 0;
	VstLiveEditorOpenCancelPending();
	VstLiveMonitorStop();
	CSasamiNotePropsDlg::CloseOpen();
	if (CSasamiNotePaletteDlg* pal = CSasamiNotePaletteDlg::Instance())
		pal->DestroyWindow();
	DestroyWindow();
}
void CSasamiFmScoreDlg::OnDestroy()
{
	ScStaffSetPreviewPump(NULL, this);
	KillTimer(kScFmPreviewTimer);
	KillTimer(kScFmMetroTimer);
	ScScoreMidiInShutdown(&m_midiIn);
	m_ui.previewActive = 0;
	CCustomBlurDialogExBase::OnDestroy();
}
void CSasamiFmScoreDlg::PostNcDestroy()
{
	if (s_inst == this) s_inst = NULL;
	CCustomBlurDialogExBase::PostNcDestroy();
	delete this;
}

void CSasamiFmScoreDlg::PushDocToText()
{
	CSasamiTextDlg* t = CSasamiTextDlg::Instance();
	if (!t || !::IsWindow(t->GetSafeHwnd())) return;
	const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* mml = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)mmlCch * sizeof(wchar_t));
	if (!mml) return;
	if (!ScFmDocToMml(&m_doc, mml, mmlCch)) {
		HeapFree(GetProcessHeap(), 0, mml);
		return;
	}
	t->SetFmTextFromScore(mml);
	HeapFree(GetProcessHeap(), 0, mml);
}

void CSasamiFmScoreDlg::PullDocFromText(int force)
{
	CSasamiTextDlg* t = CSasamiTextDlg::Instance();
	if (!t || !::IsWindow(t->GetSafeHwnd()) || !t->IsFmMode()) return;
	if (!force && !t->IsTextDirty()) {
		if (t->FmDoc()->evCount > 0)
			LoadFromDoc(*t->FmDoc());
		return;
	}
	wchar_t err[256];
	int errLine = 0;
	if (!t->CompileFmCache(&errLine, err, 256)) {
		CString st;
		st.Format(L"Text compile failed L%d: %s", errLine, err);
		m_status.SetWindowText(st);
		return;
	}
	LoadFromDoc(*t->FmDoc());
	t->MarkTextSyncedToScore();
	CString st;
	st.Format(L"Score synced from text (%d events)", m_doc.evCount);
	m_status.SetWindowText(st);
}

void CSasamiFmScoreDlg::PersistSession()
{
	PersistUiGeom();
	const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* mml = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)mmlCch * sizeof(wchar_t));
	if (!mml) return;
	if (CSasamiTextDlg* t = CSasamiTextDlg::Instance()) {
		if (::IsWindow(t->GetSafeHwnd()) && t->IsFmMode()) {
			CString s = t->GetMmlText();
			if (!s.IsEmpty())
				wcsncpy_s(mml, mmlCch, s, _TRUNCATE);
		}
	}
	if (!mml[0])
		ScFmDocToMml(&m_doc, mml, mmlCch);
	ScSessionSaveLastFm(&m_doc, mml[0] ? mml : NULL);
	HeapFree(GetProcessHeap(), 0, mml);
}

void CSasamiFmScoreDlg::SyncTextIfOpen()
{
	CSasamiTextDlg* t = CSasamiTextDlg::Instance();
	if (!t || !::IsWindow(t->GetSafeHwnd()) || !t->IsFmMode()) return;
	PushDocToText();
	RefreshBoundRoll();
}

void CSasamiFmScoreDlg::OnBnClickedText()
{
	PushDocToText();
	CSasamiTextDlg::OpenOwned(this);
}

void CSasamiFmScoreDlg::SetPreviewBtn(int playing)
{
	if (!m_btnPlay.GetSafeHwnd()) return;
	if (playing)
		m_btnPlay.SetWindowText(LL14(L"停止", L"Stop", L"Stop", L"Stop", L"Detener",
			L"정지", L"停止", L"إيقاف", L"Стоп", L"Stopp", L"Parar", L"Stop", L"Stop", L"Durdur"));
	else
		m_btnPlay.SetWindowText(LL14(L"再生確認", L"Preview", L"Aperçu", L"Anteprima", L"Vista previa",
			L"미리듣기", L"试听", L"معاينة", L"Просмотр", L"Vorschau", L"Prévia", L"Voorbeeld", L"Podgląd", L"Önizle"));
}

static void FmPreviewStopThunk(void* ctx)
{
	((CSasamiFmScoreDlg*)ctx)->AutoArrangeStop();
}

void CSasamiFmScoreDlg::AutoArrangeStop()
{
	ScStaffStopHostPreview(&m_ui);
	KillTimer(1);
	KillTimer(kScFmPreviewTimer);
	SetPreviewBtn(0);
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiFmScoreDlg::AutoArrangeRefresh()
{
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, 120);
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	NotifyEdited();
}

int CSasamiFmScoreDlg::AutoArrangePreview()
{
	const uint32_t saved = m_ui.markerTick;
	m_ui.markerTick = 0;
	OnBnClickedPlay();
	m_ui.markerTick = saved;
	return m_ui.previewActive ? 1 : 0;
}

static void FmAaRefresh(void* ctx) { ((CSasamiFmScoreDlg*)ctx)->AutoArrangeRefresh(); }
static void FmAaStop(void* ctx) { ((CSasamiFmScoreDlg*)ctx)->AutoArrangeStop(); }
static int FmAaPreview(void* ctx) { return ((CSasamiFmScoreDlg*)ctx)->AutoArrangePreview(); }

void CSasamiFmScoreDlg::OpenAutoArrange()
{
	ScAutoArrangeHost host;
	memset(&host, 0, sizeof(host));
	host.ev = m_doc.ev;
	host.evCount = &m_doc.evCount;
	host.evMax = SC_EV_MAX;
	host.ui = &m_ui;
	host.hist = &m_hist;
	host.isFm = 1;
	host.curPart = m_curCh;
	host.defMeterN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	host.defMeterD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	host.defKey = m_ui.keySig;
	host.tempoT = &m_doc.tempoT;
	host.ctx = this;
	host.refresh = FmAaRefresh;
	host.preview = FmAaPreview;
	host.stop = FmAaStop;
	const int aaOk = (ScAutoArrangeDlgRun(&host) == IDOK) ? 1 : 0;
	ScStaffRepaintChrome(this, m_bodyRc.top);
	if (aaOk) {
		m_status.SetWindowText(LL14(
			L"自動伴奏を入れました。元に戻すで消せます。",
			L"Accompaniment added. Undo removes it.",
			L"Accompagnement ajouté. Annuler le retire.",
			L"Accompagnamento aggiunto. Annulla lo toglie.",
			L"Acompañamiento añadido. Deshacer lo quita.",
			L"자동 반주를 넣었습니다. 실행 취소로 되돌립니다.",
			L"已加入自动伴奏。撤销可去掉。",
			L"أُضيفت المرافقة. التراجع يزيلها.",
			L"Аккомпанемент добавлен. Отмена убирает его.",
			L"Begleitung ergänzt. Rückgängig entfernt sie.",
			L"Acompanhamento adicionado. Desfazer remove.",
			L"Begeleiding toegevoegd. Ongedaan maken haalt het weg.",
			L"Akompaniament dodany. Cofnij go usuwa.",
			L"Eşlik eklendi. Geri al kaldırır."));
	}
}

static const wchar_t* ScFmArrangePresetTip(int preset)
{
	switch (preset) {
	case SC_ARR_HUMANIZE: return LL14(
		L"音の強さと長さに自然な揺らぎを付けます（未選択なら現在パートに適用）",
		L"Add natural variation to velocity and gate length (current part if none selected)",
		L"Variation naturelle de vélocité et durée", L"Variazione naturale dinamica/durata", L"Variación natural de velocidad y duración",
		L"강약과 길이에 자연스러운 흔들림 추가", L"为力度和时值添加自然起伏", L"تنوع طبيعي للسرعة والمدة",
		L"Естественные нюансы громкости и длительности", L"Natürliche Dynamik- und Längenschwankung",
		L"Variação natural de velocidade e duração", L"Natuurlijke variatie in aanslag en lengte",
		L"Naturalne wahania dynamiki i długości", L"Doğal hız ve uzunluk çeşitliliği");
	case SC_ARR_PUSH_PULL: return LL14(
		L"発音タイミングを拍に合わせてわずかに前後させ、ノリ（グルーヴ）を出します",
		L"Subtly nudge note timing ahead/behind the beat for groove",
		L"Décaler le timing pour un groove naturel", L"Sposta il timing per groove naturale", L"Desplazar el tiempo para groove natural",
		L"타이밍을 미세하게 앞뒤로 밀어 그루브 생성", L"微调发声时机营造律动", L"إزاحة التوقيت لإضافة إيقاع حي",
		L"Слегка сдвигать тайминг для грува", L"Timing dezent für Groove verschieben",
		L"Deslocar o tempo para groove natural", L"Timing subtiel verschuiven voor groove",
		L"Subtelnie przesuń czas dla groove'u", L"Groove için zamanlamayı hafifçe kaydır");
	case SC_ARR_EXP_WAVE: return LL14(
		L"4小節周期で強弱のうねり（クレッシェンド／デクレッシェンド）を付けます",
		L"Shape velocity with a smooth 4-bar swell",
		L"Vague de dynamique sur 4 mesures", L"Onda dinamica su 4 battute", L"Onda dinámica cada 4 compases",
		L"4마디 주기로 강약 물결 생성", L"4小节周期强弱起伏", L"تموج ديناميكي كل 4 موازير",
		L"Волна динамики на 4 такта", L"4-Takt-Dynamikwelle",
		L"Onda de dinâmica a cada 4 compassos", L"Dynamiekgolf over 4 maten",
		L"Fala dynamiki co 4 takty", L"4 ölçülük dinamik dalga");
	case SC_ARR_DRUM_HUMAN: return LL14(
		L"リズムパートに強弱アクセントと実演の揺らぎを付けます",
		L"Humanize rhythm part accents and feel",
		L"Humaniser la partie rythmique", L"Umanizza la parte ritmica", L"Humanizar parte rítmica",
		L"리듬 파트에 실연 강약과 느낌 부여", L"为节奏声部赋予真人强弱感", L"إضفاء طابع حي على الإيقاع",
		L"Оживить ритм-партию", L"Rhythmus-Dynamik beleben",
		L"Humanizar parte rítmica", L"Ritme realistischer maken",
		L"Ożyw dynamikę rytmu", L"Ritim partisine canlı his ver");
	default: return L"";
	}
}

void CSasamiFmScoreDlg::OnBnClickedArr()
{
	static int s_lastPreset = SC_ARR_HUMANIZE;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCommand(9550, LL14(L"自動伴奏…", L"Auto accompaniment…", L"Accompagnement auto…", L"Accompagnamento auto…", L"Acompañamiento auto…",
		L"자동 반주…", L"自动伴奏…", L"مرافقة تلقائية…", L"Автоаккомпанемент…", L"Auto-Begleitung…", L"Acompanhamento auto…", L"Auto-begeleiding…", L"Automatyczny akompaniament…", L"Otomatik eşlik…"),
		LL14(L"ジャンル・構成を選んでFM/SSG/リズムの自動伴奏を生成します", L"Generate FM/SSG/Rhythm accompaniment by genre and style",
			L"Générer un accompagnement FM", L"Genera accompagnamento FM", L"Generar acompañamiento FM", L"FM 자동 반주 생성", L"生成FM自动伴奏", L"توليد مرافقة FM", L"Создать FM-аккомпанемент", L"FM-Begleitung erzeugen", L"Gerar acompanhamento FM", L"FM-begeleiding genereren", L"Wygeneruj akompaniament FM", L"FM otomatik eşlik üret"));
	menu.AddSeparator();
	for (int i = 0; i < SC_ARR_COUNT; i++)
		menu.AddCheck(9200 + i, ScArrangePresetName(i), s_lastPreset == i, ScFmArrangePresetTip(i));
	menu.AddSeparator();
	menu.AddCommand(9210, LL14(L"選択に適用", L"Apply to selection", L"Sélection", L"Selezione", L"Selección", L"선택", L"选区", L"تحديد", L"Выделение", L"Auswahl", L"Seleção", L"Selectie", L"Zaznaczenie", L"Seçim"),
		LL14(L"チェック中の表情付けを選択音符に適用します（未選択なら現在パート）", L"Apply checked preset to selection (or current part if none selected)", L"Appliquer à la sélection", L"Applica alla selezione", L"Aplicar a la selección", L"선택에 적용", L"应用到选区", L"تطبيق على التحديد", L"Применить к выделению", L"Auf Auswahl anwenden", L"Aplicar à seleção", L"Op selectie toepassen", L"Zastosuj do zaznaczenia", L"Seçime uygula"));
	menu.AddCommand(9211, LL14(L"パートに適用", L"Apply to part", L"Partie", L"Parte", L"Parte", L"파트", L"声部", L"جزء", L"Партия", L"Part", L"Parte", L"Partij", L"Partia", L"Parti"),
		LL14(L"チェック中の表情付けを今のパート全体に適用します", L"Apply checked preset to the current part", L"Appliquer à la partie", L"Applica alla parte", L"Aplicar a la parte", L"파트에 적용", L"应用到声部", L"تطبيق على الجزء", L"Применить к партии", L"Auf Part anwenden", L"Aplicar à parte", L"Op partij toepassen", L"Zastosuj do partii", L"Partiye uygula"));
	menu.AddCommand(9212, LL14(L"全体に適用", L"Apply to all", L"Tout", L"Tutto", L"Todo", L"전체", L"全部", L"الكل", L"Всё", L"Alles", L"Tudo", L"Alles", L"Wszystko", L"Tümü"),
		LL14(L"チェック中の表情付けを全パートに適用します", L"Apply checked preset to all parts", L"Appliquer à tout", L"Applica a tutto", L"Aplicar a todo", L"전체에 적용", L"应用到全部", L"تطبيق على الكل", L"Применить ко всем", L"Auf alle anwenden", L"Aplicar a tudo", L"Op alles toepassen", L"Zastosuj do całości", L"Tümüne uygula"));
	menu.AddSeparator();
	for (int i = 0; i < SC_CHORD_TYPE_COUNT; i++)
		menu.AddCheck(9300 + i, ScChordTypeName(i), m_ui.chordMode && m_ui.chordType == i,
			LL14(L"音符入力時にこのコード構成音で和音入力するモードを切り替えます", L"Toggle chord entry mode with this chord voicing", L"Mode accord", L"Modo accordo", L"Modo acorde", L"화음 입력 모드", L"和弦输入模式", L"وضع الوتر", L"Режим аккорда", L"Akkord-Eingabemodus", L"Modo acorde", L"Akkoordmodus", L"Tryb akordu", L"Akor giriş modu"));
	menu.AddCommand(9320, LL14(L"選択を和音化", L"Expand selection", L"Étendre sélection", L"Espandi selezione", L"Expandir selección", L"선택 화음화", L"选区成和弦", L"توسيع", L"Расширить", L"Auswahl erweitern", L"Expandir", L"Uitbreiden", L"Rozszerz", L"Seçimi genişlet"),
		LL14(L"選択中の単音を指定コードの和音へ展開します（未選択なら現在パート全体）", L"Expand selected single notes into chords (or whole current part if unselected)", L"Étendre en accords", L"Espandi in accordi", L"Expandir en acordes", L"선택 음을 화음으로 전개", L"将选区单音展开为和弦", L"توسيع إلى أوتار", L"Развернуть в аккорды", L"In Akkorde erweitern", L"Expandir em acordes", L"Uitbreiden naar akkoorden", L"Rozwiń do akordów", L"Seçimi akora genişlet"));
	menu.AddCommand(9321, LL14(L"コード記号…", L"From symbol…", L"Symbole…", L"Simbolo…", L"Símbolo…", L"코드 기호…", L"和弦记号…", L"رمز…", L"Символ…", L"Symbol…", L"Símbolo…", L"Symbool…", L"Symbol…", L"Sembol…"),
		LL14(L"C / Am7 / G7 などのコード記号を入力してマーカー位置に和音を配置します", L"Enter a chord symbol (e.g. C, Am7, G7) to insert at the marker", L"Insérer un accord par symbole", L"Inserisci accordo da simbolo", L"Insertar acorde por símbolo", L"코드 기호로 화음 삽입", L"输入和弦符号插入和弦", L"إدراج وتر من رمز", L"Вставить аккорд по символу", L"Akkord per Symbol einfügen", L"Inserir acorde por símbolo", L"Akkoord via symbool invoegen", L"Wstaw akord z symbolu", L"Sembolden akor ekle"));
	menu.AddSeparator();
	for (int i = 0; i < SC_PAT_COUNT; i++)
		menu.AddCheck(9400 + i, ScPatternName(i), m_ui.patternMode && m_ui.patternId == i,
			LL14(L"クリックした位置にこのリズムパターンを連続配置するモードを切り替えます", L"Toggle rhythm pattern placement mode", L"Mode motif rythmique", L"Modo pattern ritmico", L"Modo patrón rítmico", L"리듬 패턴 입력 모드", L"节奏型输入模式", L"وضع النمط", L"Режим ритм-паттерна", L"Rhythmusmuster-Modus", L"Modo padrão", L"Patroonmodus", L"Tryb wzorca", L"Ritim kalıbı modu"));
	CPoint pt; GetCursorPos(&pt);
	const UINT cmd = menu.Track(pt, this);
	if (cmd == 9550) {
		OpenAutoArrange();
		return;
	}
	int runScope = -1;
	if (cmd >= 9200 && cmd < 9200 + (UINT)SC_ARR_COUNT) {
		s_lastPreset = (int)(cmd - 9200);
		runScope = SC_ARR_SEL;
	} else if (cmd >= 9210 && cmd <= 9212) {
		runScope = (int)(cmd - 9210);
	}
	if (runScope >= 0) {
		HistPush();
		const int n = ScArrangeApply(m_doc.ev, &m_doc.evCount, &m_ui, m_curCh, runScope, s_lastPreset, 60);
		ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
		RefreshStrip();
		PushDocToText();
		RefreshBoundRoll();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		if (n > 0)
			st.Format(LL14(L"%s: %d音に適用（Ctrl+Zで戻せます）", L"%s: applied to %d notes (Ctrl+Z to undo)",
				L"%s : appliqué à %d notes", L"%s: applicato a %d note", L"%s: aplicado a %d notas",
				L"%s: %d음에 적용", L"%s：已应用到 %d 个音符", L"%s: طُبّق على %d نغمة",
				L"%s: применено к %d нотам", L"%s: auf %d Noten angewandt", L"%s: aplicado a %d notas",
				L"%s: toegepast op %d noten", L"%s: zastosowano do %d nut", L"%s: %d notaya uygulandı"),
				ScArrangePresetName(s_lastPreset), n);
		else
			st.Format(LL14(L"%s: 対象の音符がありません", L"%s: no notes in scope",
				L"%s : aucune note", L"%s: nessuna nota", L"%s: sin notas",
				L"%s: 대상 음표 없음", L"%s：无目标音符", L"%s: لا توجد نغمات",
				L"%s: нет нот", L"%s: keine Noten", L"%s: sem notas", L"%s: geen noten", L"%s: brak nut", L"%s: nota yok"),
				ScArrangePresetName(s_lastPreset));
		m_status.SetWindowText(st);
	} else if (cmd >= 9300 && cmd < 9300 + (UINT)SC_CHORD_TYPE_COUNT) {
		const int t = (int)(cmd - 9300);
		if (m_ui.chordMode && m_ui.chordType == t) {
			m_ui.chordMode = 0;
			m_status.SetWindowText(LL14(L"和音モード OFF", L"Chord mode OFF", L"Mode accord OFF", L"Modo accordo OFF", L"Modo acorde OFF", L"화음모드 OFF", L"和弦模式关", L"وضع الوتر OFF", L"Режим акк OFF", L"Akkordmodus AUS", L"Modo acorde OFF", L"Akkoordmodus UIT", L"Tryb akordu OFF", L"Akor modu KAPALI"));
		} else {
			m_ui.chordMode = 1;
			m_ui.patternMode = 0;
			m_ui.chordType = t;
			int semis[8];
			m_ui.chordVoices = ScChordIntervals(t, semis, 8);
			if (m_ui.chordVoices < 2) m_ui.chordVoices = 2;
			m_ui.tool = SC_TOOL_PENCIL;
			m_status.SetWindowText(ScChordTypeName(m_ui.chordType));
		}
		InvalidateRect(m_bodyRc, FALSE);
	} else if (cmd == 9320) {
		HistPush();
		uint32_t t0 = 0, t1 = 0xFFFFFFFFu;
		if (m_ui.nSel > 0 || m_ui.selEv >= 0) {
			t0 = 0xFFFFFFFFu; t1 = 0;
			for (int i = 0; i < m_doc.evCount; i++) {
				int sel = 0;
				if (m_ui.nSel > 0) {
					for (int s = 0; s < m_ui.nSel; s++) if (m_ui.selList[s] == i) sel = 1;
				} else if (m_ui.selEv == i) sel = 1;
				if (!sel) continue;
				if (m_doc.ev[i].tick < t0) t0 = m_doc.ev[i].tick;
				if (m_doc.ev[i].tick + m_doc.ev[i].dur > t1) t1 = m_doc.ev[i].tick + m_doc.ev[i].dur;
			}
		}
		ScChordExpandNotes(m_doc.ev, &m_doc.evCount, SC_EV_MAX, m_curCh, t0, t1, m_ui.chordType, m_ui.chordVoices);
		ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
		PushDocToText();
		RefreshBoundRoll();
		InvalidateRect(m_bodyRc, FALSE);
	} else if (cmd == 9321) {
		wchar_t symBuf[64] = L"C";
		if (CSasamiSimpleInputDlg::AskText(this,
			LL14(L"コード", L"Chord", L"Accord", L"Accordo", L"Acorde", L"코드", L"和弦", L"وتر", L"Аккорд", L"Akkord", L"Acorde", L"Akkoord", L"Akor", L"Akor"),
			L"C / Am7 / G7 …", symBuf, 64) == IDOK) {
			HistPush();
			const int oldN = m_doc.evCount;
			ScChordFromSymbol(m_doc.ev, &m_doc.evCount, SC_EV_MAX, m_curCh,
				m_ui.markerTick, m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN, 100, symBuf, 4);
			for (int i = oldN; i < m_doc.evCount; i++) {
				if (m_doc.ev[i].kind == SC_EV_NOTE && (int)m_doc.ev[i].ch == m_curCh) {
					m_doc.ev[i].kind = SC_EV_FM_NOTE;
					m_doc.ev[i].a = MidiToFmNoteByte(m_doc.ev[i].a);
				}
			}
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			PushDocToText();
			RefreshBoundRoll();
			InvalidateRect(m_bodyRc, FALSE);
		}
	} else if (cmd >= 9400 && cmd < 9400 + (UINT)SC_PAT_COUNT) {
		const int id = (int)(cmd - 9400);
		if (m_ui.patternMode && m_ui.patternId == id) {
			m_ui.patternMode = 0;
			m_status.SetWindowText(LL14(L"パターンモード OFF", L"Pattern mode OFF", L"Mode motif OFF", L"Modo pattern OFF", L"Modo patrón OFF", L"패턴모드 OFF", L"型模式关", L"وضع النمط OFF", L"Режим паттерна OFF", L"Mustermodus AUS", L"Modo padrão OFF", L"Patroonmodus UIT", L"Tryb wzorca OFF", L"Desen modu KAPALI"));
		} else {
			m_ui.patternMode = 1;
			m_ui.chordMode = 0;
			m_ui.patternId = id;
			m_ui.tool = SC_TOOL_PENCIL;
			m_status.SetWindowText(ScPatternName(id));
		}
		InvalidateRect(m_bodyRc, FALSE);
	}
}

LRESULT CSasamiFmScoreDlg::OnPalQueryState(WPARAM, LPARAM lParam)
{
	SasamiPalLayoutState* st = (SasamiPalLayoutState*)lParam;
	if (!st) return 0;
	const int defN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int defD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	const uint32_t barTick = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, m_ui.markerTick, defN, defD);
	int mn = defN, md = defD;
	ScStaffMeterAtTick(m_doc.ev, m_doc.evCount, barTick, defN, defD, &mn, &md);
	st->meterN = mn;
	st->meterD = md;
	st->keySig = ScStaffKeySigAtTick(m_doc.ev, m_doc.evCount, barTick, m_ui.keySig);
	st->clef = m_ui.clefAuto[m_curCh] ? 4 : ScStaffClefModeAt(&m_ui, m_curCh, barTick, m_doc.ev, m_doc.evCount);
	st->nSel = m_ui.nSel;
	st->previewNote = -1;
	st->curCh = m_curCh;
	if (m_ui.nSel > 0 && m_ui.selList[0] >= 0 && m_ui.selList[0] < m_doc.evCount
		&& m_doc.ev[m_ui.selList[0]].kind == SC_EV_NOTE)
		st->previewNote = (int)m_doc.ev[m_ui.selList[0]].a;
	return 1;
}

LRESULT CSasamiFmScoreDlg::OnPalLayout(WPARAM w, LPARAM l)
{
	const int kind = (int)(l & 0xFF);
	const int b = (int)((l >> 16) & 0xFFFF);
	if (kind == SASAMI_PAL_LAYOUT_METER) {
		const int defN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
		const int defD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
		const uint32_t barTick = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, m_ui.markerTick, defN, defD);
		ApplyMeterAtBar(barTick, (int)w, b);
		if (CSasamiLayoutPaletteDlg* pal = CSasamiLayoutPaletteDlg::Instance())
			pal->InvalidateBody();
	}
	return 0;
}

void CSasamiFmScoreDlg::ApplyLayoutPalCmd(int cmdId)
{
	const int defN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int defD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	const uint32_t barTick = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, m_ui.markerTick, defN, defD);
	int numer = 0, denom = 0;
	if (ScStaffMeterFromPalCmd(cmdId, &numer, &denom)) {
		ApplyMeterAtBar(barTick, numer, denom);
		goto refresh_pal;
	}
	if (cmdId >= SASAMI_PAL_CMD_KEY_BASE && cmdId < SASAMI_PAL_CMD_KEY_BASE + 15) {
		const int ks = cmdId - SASAMI_PAL_CMD_KEY_BASE - 7;
		HistPush();
		ScFmAddKey(&m_doc, barTick, ks);
		m_ui.keySig = ks;
		InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_METER_CUSTOM) {
		int numer = defN, denom = defD;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"Time signature", L"Numerator (1–32)", numer, 1, 32, &numer) == IDOK
			&& CSasamiSimpleInputDlg::AskNumber(this, L"Time signature", L"Denominator (1–32)", denom, 1, 32, &denom) == IDOK)
			ApplyMeterAtBar(barTick, numer, denom);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_METER_DEL) {
		HistPush();
		for (int i = m_doc.evCount - 1; i >= 0; i--) {
			if (m_doc.ev[i].kind != SC_EV_METER || m_doc.ev[i].tick != barTick) continue;
			for (int j = i; j + 1 < m_doc.evCount; j++)
				m_doc.ev[j] = m_doc.ev[j + 1];
			m_doc.evCount--;
		}
		SyncMeterFromDoc();
		InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_KEY) {
		int ks = m_ui.keySig;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"Key signature",
			L"sharps +1..+7 / flats -1..-7 / 0=C", m_ui.keySig, -7, 7, &ks) == IDOK) {
			HistPush();
			ScFmAddKey(&m_doc, barTick, ks);
			m_ui.keySig = ks;
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_CLEF_AUTO) {
		if (!ScStaffIsOpnaRhythmTrack(1, m_curCh)) {
			HistPush();
			m_ui.clefAuto[m_curCh] = 1;
			ScStaffDropKindOnCh(m_doc.ev, &m_doc.evCount, SC_EV_CLEF, m_curCh);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			UpdateScrollBars();
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
	if (cmdId >= SASAMI_PAL_CMD_CLEF_G && cmdId <= SASAMI_PAL_CMD_CLEF_DR) {
		const int clef = cmdId - SASAMI_PAL_CMD_CLEF_G;
		HistPush();
		m_ui.clefAuto[m_curCh] = 0;
		ScFmAddClef(&m_doc, barTick, m_curCh, clef);
		m_ui.clef[m_curCh] = clef;
		if (ScStaffIsOpnaRhythmTrack(1, m_curCh)) {
			m_ui.clef[m_curCh] = 3;
			m_ui.clefAuto[m_curCh] = 0;
		}
		ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_PLUS || cmdId == SASAMI_PAL_CMD_TR_MINUS) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_PLUS) ? 1 : -1;
		const int n = ScTransposeFmSelected(m_doc.ev, m_doc.evCount, &m_ui, semi);
		if (n > 0) InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_SEL_P12 || cmdId == SASAMI_PAL_CMD_TR_SEL_M12) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_SEL_P12) ? 12 : -12;
		const int n = ScTransposeFmSelected(m_doc.ev, m_doc.evCount, &m_ui, semi);
		if (n > 0) InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_PART_PLUS || cmdId == SASAMI_PAL_CMD_TR_PART_MINUS) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_PART_PLUS) ? 1 : -1;
		const int n = ScTransposeFmChannel(m_doc.ev, m_doc.evCount, m_curCh, semi);
		if (n > 0) InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_ALL_PLUS || cmdId == SASAMI_PAL_CMD_TR_ALL_MINUS) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_ALL_PLUS) ? 1 : -1;
		const int n = ScTransposeFmAll(m_doc.ev, m_doc.evCount, semi);
		if (n > 0) InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
refresh_pal:
	if (CSasamiLayoutPaletteDlg* pal = CSasamiLayoutPaletteDlg::Instance())
		pal->InvalidateBody();
}

void CSasamiFmScoreDlg::ApplyMeterAtBar(uint32_t tick, int numer, int denom)
{
	HistPush();
	const int defN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int defD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	tick = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, tick, defN, defD);
	if (ScFmAddMeter(&m_doc, tick, numer, denom)) {
		SyncMeterFromDoc();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		st.Format(L"@METER %d/%d @ bar tick %u (score display)", numer, denom, (unsigned)tick);
		m_status.SetWindowText(st);
	}
}

UINT CSasamiFmScoreDlg::RunLayoutMenu(uint32_t atTick, CPoint screenPt)
{
	static const struct { int n, d; const wchar_t* label; } kPreset[] = {
		{ 2, 4, L"2/4" }, { 3, 4, L"3/4" }, { 4, 4, L"4/4" }, { 5, 4, L"5/4" },
		{ 6, 8, L"6/8" }, { 7, 8, L"7/8" }, { 9, 8, L"9/8" },
	};
	const int defN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int defD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	const uint32_t barTick = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, atTick, defN, defD);
	int curN = defN, curD = defD;
	ScStaffMeterAtTick(m_doc.ev, m_doc.evCount, barTick, defN, defD, &curN, &curD);

	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	CString hdr;
	hdr.Format(L"tick %u  %d/%d", (unsigned)barTick, curN, curD);
	CCustomPopupMenu* meter = menu.AddSubMenu(LL14(L"拍子をここに", L"Set meter here", L"Mesure ici", L"Misura qui", L"Compás aquí",
		L"박자", L"拍号", L"إيقاع", L"Размер", L"Taktart", L"Compasso", L"Maat", L"Metrum", L"Ölçü"), hdr);
	for (int i = 0; i < (int)(sizeof(kPreset) / sizeof(kPreset[0])); i++)
		meter->AddCommand(9501 + (UINT)i, kPreset[i].label);
	meter->AddCommand(9511, LL14(L"拍子を指定…", L"Custom meter…", L"Mesure perso…", L"Misura…", L"Compás…",
		L"박자 지정…", L"自定义拍号…", L"إيقاع…", L"Свой размер…", L"Taktart…", L"Compasso…", L"Maat…", L"Metrum…", L"Ölçü…"));
	meter->AddCommand(9513, LL14(L"拍子変更を削除", L"Remove meter change", L"Supprimer mesure", L"Rimuovi misura", L"Quitar compás",
		L"박자 삭제", L"删除拍号变更", L"حذف الإيقاع", L"Удалить размер", L"Taktart entfernen", L"Remover compasso", L"Maat verwijderen", L"Usuń metrum", L"Ölçüyü sil"));
	menu.AddCommand(9512, LL14(L"調号…", L"Key signature…", L"Armature…", L"Armatura…", L"Armadura…",
		L"조표…", L"调号…", L"دليل…", L"Тональность…", L"Vorzeichen…", L"Armadura…", L"Toonsoort…", L"Tonacja…", L"Armatür…"));
	menu.AddSeparator();
	CCustomPopupMenu* tr = menu.AddSubMenu(LL14(L"移調（表示）", L"Transpose (display)", L"Transposer (affichage)", L"Trasporre (visual)", L"Transponer (visual)",
		L"이조（표시）", L"移调（显示）", L"نقل", L"Транспонирование", L"Transponieren", L"Transpor", L"Transponeren", L"Transponuj", L"Transpoze"), L"");
	tr->AddCommand(9520, LL14(L"選択 +1半音", L"Selection +1 semitone", L"Sélection +1", L"Selezione +1", L"Selección +1",
		L"선택 +1", L"选区 +1半音", L"تحديد +1", L"Выделение +1", L"Auswahl +1", L"Seleção +1", L"Selectie +1", L"Zaznaczenie +1", L"Seçim +1"));
	tr->AddCommand(9521, LL14(L"選択 -1半音", L"Selection -1 semitone", L"Sélection -1", L"Selezione -1", L"Selección -1",
		L"선택 -1", L"选区 -1半音", L"تحديد -1", L"Выделение -1", L"Auswahl -1", L"Seleção -1", L"Selectie -1", L"Zaznaczenie -1", L"Seçim -1"));
	tr->AddCommand(9522, LL14(L"選択 +1オクターブ", L"Selection +1 octave", L"Sélection +12", L"Selezione +12", L"Selección +12",
		L"선택 +12", L"选区 +1八度", L"تحديد +12", L"Выделение +12", L"Auswahl +12", L"Seleção +12", L"Selectie +12", L"Zaznaczenie +12", L"Seçim +12"));
	tr->AddCommand(9523, LL14(L"選択 -1オクターブ", L"Selection -1 octave", L"Sélection -12", L"Selezione -12", L"Selección -12",
		L"선택 -12", L"选区 -1八度", L"تحديد -12", L"Выделение -12", L"Auswahl -12", L"Seleção -12", L"Selectie -12", L"Zaznaczenie -12", L"Seçim -12"));
	tr->AddSeparator();
	tr->AddCommand(9524, LL14(L"パート +1半音", L"Part +1 semitone", L"Partie +1", L"Parte +1", L"Parte +1",
		L"파트 +1", L"声部 +1半音", L"جزء +1", L"Партия +1", L"Part +1", L"Parte +1", L"Partij +1", L"Partia +1", L"Parti +1"));
	tr->AddCommand(9525, LL14(L"パート -1半音", L"Part -1 semitone", L"Partie -1", L"Parte -1", L"Parte -1",
		L"파트 -1", L"声部 -1半音", L"جزء -1", L"Партия -1", L"Part -1", L"Parte -1", L"Partij -1", L"Partia -1", L"Parti -1"));
	tr->AddCommand(9526, LL14(L"全体 +1半音", L"All +1 semitone", L"Tout +1", L"Tutto +1", L"Todo +1",
		L"전체 +1", L"全部 +1半音", L"الكل +1", L"Всё +1", L"Alles +1", L"Tudo +1", L"Alles +1", L"Wszystko +1", L"Tümü +1"));
	tr->AddCommand(9527, LL14(L"全体 -1半音", L"All -1 semitone", L"Tout -1", L"Tutto -1", L"Todo -1",
		L"전체 -1", L"全部 -1半音", L"الكل -1", L"Всё -1", L"Alles -1", L"Tudo -1", L"Alles -1", L"Wszystko -1", L"Tümü -1"));

	const UINT cmd = menu.Track(screenPt, this);
	if (cmd >= 9501 && cmd < 9501 + (UINT)(sizeof(kPreset) / sizeof(kPreset[0]))) {
		const int i = (int)(cmd - 9501);
		ApplyMeterAtBar(barTick, kPreset[i].n, kPreset[i].d);
	} else if (cmd == 9511) {
		int numer = curN, denom = curD;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"Time signature", L"Numerator (1–32)", numer, 1, 32, &numer) == IDOK
			&& CSasamiSimpleInputDlg::AskNumber(this, L"Time signature", L"Denominator (1–32)", denom, 1, 32, &denom) == IDOK)
			ApplyMeterAtBar(barTick, numer, denom);
	} else if (cmd == 9512) {
		int ks = m_ui.keySig;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"Key signature",
			L"sharps +1..+7 / flats -1..-7 / 0=C", m_ui.keySig, -7, 7, &ks) == IDOK) {
			m_ui.keySig = ks;
			InvalidateRect(m_bodyRc, FALSE);
		}
	} else if (cmd == 9513) {
		HistPush();
		for (int i = m_doc.evCount - 1; i >= 0; i--) {
			if (m_doc.ev[i].kind != SC_EV_METER || m_doc.ev[i].tick != barTick) continue;
			for (int j = i; j + 1 < m_doc.evCount; j++)
				m_doc.ev[j] = m_doc.ev[j + 1];
			m_doc.evCount--;
		}
		SyncMeterFromDoc();
		InvalidateRect(m_bodyRc, FALSE);
		m_status.SetWindowText(LL14(L"拍子変更を削除", L"Meter change removed", L"Mesure supprimée", L"Misura rimossa", L"Compás eliminado",
			L"박자 삭제", L"已删除拍号变更", L"تم حذف الإيقاع", L"Размер удалён", L"Taktart entfernt", L"Compasso removido", L"Maat verwijderd", L"Usunięto metrum", L"Ölçü silindi"));
	} else if (cmd >= 9520 && cmd <= 9527) {
		HistPush();
		int n = 0;
		const int semi = (cmd == 9520 || cmd == 9524 || cmd == 9526) ? 1
			: (cmd == 9521 || cmd == 9525 || cmd == 9527) ? -1
			: (cmd == 9522) ? 12 : -12;
		if (cmd == 9520 || cmd == 9521 || cmd == 9522 || cmd == 9523)
			n = ScTransposeFmSelected(m_doc.ev, m_doc.evCount, &m_ui, semi);
		else if (cmd == 9524 || cmd == 9525)
			n = ScTransposeFmChannel(m_doc.ev, m_doc.evCount, m_curCh, semi);
		else
			n = ScTransposeFmAll(m_doc.ev, m_doc.evCount, semi);
		if (n > 0) {
			InvalidateRect(m_bodyRc, FALSE);
			CString st;
			st.Format(LL14(L"移調 %d 音（表示）", L"Transposed %d notes (display)", L"%d notes transposées", L"%d note trasposte", L"%d notas",
				L"%d음 이조", L"移调 %d 个音", L"%d نغمة", L"Транспонировано %d", L"%d Noten", L"%d notas", L"%d noten", L"%d nut", L"%d nota"), n);
			m_status.SetWindowText(st);
		}
	}
	return cmd;
}

void CSasamiFmScoreDlg::OnBnClickedLayout()
{
	CRect rc;
	if (m_btnLayout.GetSafeHwnd())
		m_btnLayout.GetWindowRect(&rc);
	else
		GetWindowRect(&rc);
	CPoint pt(rc.left, rc.bottom);
	CSasamiLayoutPaletteDlg::OpenNear(this, pt);
}

void CSasamiFmScoreDlg::OnBnClickedRoll()
{
	m_ui.showRollSplit ^= 1;
	LayoutChrome();
	CSasamiPianoRollDlg::OpenForFm(this);
	ScStaffInvalidateBelowCaption(this);
}

void CSasamiFmScoreDlg::CycleClefTrack(int tr)
{
	if (tr < 0 || tr >= 32) return;
	if (ScStaffIsOpnaRhythmTrack(1, tr)) {
		m_ui.clef[tr] = 3;
		m_ui.clefAuto[tr] = 0;
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	HistPush();
	m_curCh = tr;
	if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
	const int nowAuto = ScStaffCycleClefChip(&m_ui, tr);
	if (nowAuto)
		ScStaffDropKindOnCh(m_doc.ev, &m_doc.evCount, SC_EV_CLEF, tr);
	else
		ScFmAddClef(&m_doc, 0, tr, m_ui.clef[tr]);
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	InvalidateRect(m_bodyRc, FALSE);
	if (CSasamiLayoutPaletteDlg* pal = CSasamiLayoutPaletteDlg::Instance())
		pal->InvalidateBody();
}

void CSasamiFmScoreDlg::HistPush()
{
	ScScoreHistPush(&m_hist, m_doc.ev, m_doc.evCount);
	SyncTextIfOpen();
	RefreshBoundRoll();
}

void CSasamiFmScoreDlg::NotifyEdited()
{
	SyncTextIfOpen();
	RefreshBoundRoll();
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	ScStaffInvalidateBodyRect(this, m_bodyRc);
	if (m_rollRc.Width() > 0)
		InvalidateRect(m_rollRc, FALSE);
}

void CSasamiFmScoreDlg::RefreshBoundRoll()
{
	if (CSasamiPianoRollDlg* r = CSasamiPianoRollDlg::InstanceFm())
		r->Refresh();
	if (m_ui.showRollSplit)
		InvalidateRect(m_rollRc, FALSE);
}

void CSasamiFmScoreDlg::SyncMidiInCombos()
{
	if (!m_midiInDev.GetSafeHwnd()) return;
	ScScoreMidiInFillDeviceCombo(m_midiInDev.GetSafeHwnd());
	m_midiInMode.ResetContent();
	m_midiInMode.AddString(LL14(L"OFF", L"OFF", L"OFF", L"OFF", L"OFF", L"OFF", L"关", L"OFF", L"OFF", L"AUS", L"OFF", L"UIT", L"WYŁ", L"KAPALI"));
	m_midiInMode.AddString(LL14(L"Step", L"Step", L"Pas", L"Step", L"Paso", L"스텝", L"步进", L"خطوة", L"Шаг", L"Schritt", L"Passo", L"Stap", L"Krok", L"Adım"));
	m_midiInMode.AddString(LL14(L"Realtime", L"Realtime", L"Temps réel", L"Realtime", L"Tiempo real", L"실시간", L"实时", L"فوري", L"Реалтайм", L"Echtzeit", L"Tempo real", L"Realtime", L"Realtime", L"Gerçek zaman"));
	m_midiInMode.SetCurSel(m_midiIn.mode);
	if (m_midiInDev.GetSafeHwnd()) m_midiInDev.SetAeroMode(FALSE);
	if (m_midiInMode.GetSafeHwnd()) m_midiInMode.SetAeroMode(FALSE);
	if (m_btnArr.GetSafeHwnd()) { m_btnArr.SetAeroMode(FALSE); m_btnArr.SetFlat(TRUE); m_btnArr.SetWindowText(LL14(L"アレンジ", L"Arrange", L"Arrange", L"Arrange", L"Arran.", L"어레인지", L"编曲", L"ترتيب", L"Аранж", L"Arrange", L"Arranjo", L"Arrange", L"Aranż", L"Arrange")); }
	if (m_btnLayout.GetSafeHwnd()) { m_btnLayout.SetAeroMode(FALSE); m_btnLayout.SetFlat(TRUE); m_btnLayout.SetWindowText(LL14(L"譜表", L"Layout", L"Portée", L"Impag.", L"Layout", L"보표", L"谱表", L"تخطيط", L"Партитура", L"Notation", L"Layout", L"Layout", L"Układ", L"Düzen")); }
	if (m_btnRoll.GetSafeHwnd()) { m_btnRoll.SetAeroMode(FALSE); m_btnRoll.SetFlat(TRUE); m_btnRoll.SetWindowText(LL14(L"ピアノロール", L"Piano roll", L"Piano roll", L"Piano roll", L"Piano roll", L"피아노 롤", L"钢琴卷帘", L"رول بيانو", L"Пианоролл", L"Klavierrolle", L"Piano roll", L"Piano-roll", L"Rolka", L"Piyano rulosu")); }
}

void CSasamiFmScoreDlg::OnCbnMidiIn()
{
	if (!m_midiInDev.GetSafeHwnd()) return;
	const int di = m_midiInDev.GetCurSel();
	const int dev = (di >= 0) ? (int)m_midiInDev.GetItemData(di) : -1;
	const int mode = m_midiInMode.GetCurSel();
	ScScoreMidiInSetMode(&m_midiIn, mode >= 0 ? mode : 0);
	if (!ScScoreMidiInOpen(&m_midiIn, m_hWnd, dev)) {
		m_status.SetWindowText(LL14(L"MIDI In を開けません", L"MIDI In open failed", L"Échec ouverture MIDI In", L"Apertura MIDI In non riuscita", L"Error al abrir MIDI In",
			L"MIDI In 열기 실패", L"无法打开 MIDI In", L"فشل فتح MIDI In", L"Не удалось открыть MIDI In", L"MIDI-In öffnen fehlgeschlagen", L"Falha ao abrir MIDI In", L"MIDI-In openen mislukt", L"Nie udało się otworzyć MIDI In", L"MIDI In açılamadı"));
		return;
	}
	if (m_midiIn.mode == SC_MIDIIN_REALTIME) {
		double bpm = (13000.0 * 120.0) / (double)max(1, m_doc.tempoT);
		uint32_t loopEnd = 0;
		if (m_ui.loopATick >= 0 && m_ui.loopBTick > m_ui.loopATick) {
			m_ui.markerTick = (uint32_t)m_ui.loopATick;
			loopEnd = (uint32_t)m_ui.loopBTick;
		}
		if (m_midiIn.overdub && loopEnd > m_ui.markerTick) {
			HistPush();
			ScDeleteNotesInRange(m_doc.ev, &m_doc.evCount, m_curCh, m_ui.markerTick, loopEnd);
		}
		ScScoreMidiInStartRealtime(&m_midiIn, m_ui.markerTick, loopEnd, bpm);
		m_metroBeat = 0;
		const UINT ms = (UINT)max(50.0, 60000.0 / max(1.0, bpm));
		SetTimer(kScFmMetroTimer, ms, NULL);
		m_status.SetWindowText(LL14(
			L"FM Realtime録音中 — 鍵盤を弾く（停止はモードOFF）",
			L"FM Realtime MIDI In — play keyboard (mode OFF to stop)",
			L"FM temps réel — joue (mode OFF pour arrêter)",
			L"FM realtime — suona (mode OFF per fermare)",
			L"FM realtime — toca (modo OFF para parar)",
			L"FM 실시간 녹음 — 건반 (정지는 모드 OFF)",
			L"FM实时录音 — 弹键盘（OFF停止）",
			L"تسجيل FM فوري — اعزف (OFF للإيقاف)",
			L"FM реалтайм — играйте (OFF для стопа)",
			L"FM-Echtzeit — spielen (AUS zum Stoppen)",
			L"FM realtime — toque (OFF para parar)",
			L"FM-realtime — speel (UIT om te stoppen)",
			L"FM realtime — graj (WYŁ aby zatrzymać)",
			L"FM gerçek zaman — çalın (OFF ile durdur)"));
	} else {
		KillTimer(kScFmMetroTimer);
		ScScoreMidiInStopRealtime(&m_midiIn);
		if (m_midiIn.mode == SC_MIDIIN_STEP)
			m_status.SetWindowText(LL14(L"Step入力 — NoteOnで赤バーに配置", L"Step entry — NoteOn places at red bar", L"Entrée pas — NoteOn au curseur", L"Step — NoteOn sul cursore", L"Paso — NoteOn en barra", L"스텝 입력 — NoteOn으로 배치", L"步进 — NoteOn在红条放置", L"خطوة — NoteOn عند الشريط", L"Шаг — NoteOn на красной черте", L"Schritt — NoteOn an Markierung", L"Passo — NoteOn na barra", L"Stap — NoteOn bij rode balk", L"Krok — NoteOn na czerwonym pasku", L"Adım — NoteOn kırmızı çubuğa"));
		else
			m_status.SetWindowText(LL14(L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In 关", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In AUS", L"MIDI In OFF", L"MIDI In UIT", L"MIDI In WYŁ", L"MIDI In KAPALI"));
	}
}

void CSasamiFmScoreDlg::ApplyFollowScroll()
{
	ScStaffApplyFollowScrollSmooth(&m_ui, m_doc.ev, m_doc.evCount);
}

LRESULT CSasamiFmScoreDlg::OnScoreMidi(WPARAM w, LPARAM)
{
	const DWORD msg = (DWORD)w;
	const int st = (int)(msg & 0xF0);
	const int data1 = (int)((msg >> 8) & 0xFF);
	const int data2 = (int)((msg >> 16) & 0xFF);
	if (st == 0x90 && data2 > 0) {
		if (m_midiIn.mode == SC_MIDIIN_STEP) {
			HistPush();
			int dur = m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN;
			ScFmAddNote(&m_doc, m_ui.markerTick, m_curCh, MidiToFmNoteByte(data1), dur);
			m_ui.markerTick += (uint32_t)dur;
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		} else if (m_midiIn.mode == SC_MIDIIN_REALTIME && m_midiIn.recording) {
			uint32_t tick = ScScoreMidiInQuantizeTick(&m_midiIn, ScScoreMidiInNowTick(&m_midiIn, SC_PPQN), SC_PPQN, 1);
			m_midiIn.heldNote[data1 & 127] = data2 > 0 ? data2 : 1;
			m_midiIn.heldOnTick[data1 & 127] = tick;
			m_ui.markerTick = tick;
		}
		return 0;
	}
	if (st == 0x80 || (st == 0x90 && data2 == 0)) {
		if (m_midiIn.mode == SC_MIDIIN_REALTIME && m_midiIn.recording && m_midiIn.heldNote[data1 & 127]) {
			uint32_t t0 = m_midiIn.heldOnTick[data1 & 127];
			uint32_t t1 = ScScoreMidiInQuantizeTick(&m_midiIn, ScScoreMidiInNowTick(&m_midiIn, SC_PPQN), SC_PPQN, 1);
			int dur = (int)(t1 - t0);
			if (dur < 1) dur = SC_PPQN / 4;
			HistPush();
			ScFmAddNote(&m_doc, t0, m_curCh, MidiToFmNoteByte(data1), dur);
			m_midiIn.heldNote[data1 & 127] = 0;
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return 0;
	}
	return 0;
}

