#include "stdafx.h"
#include "ogg.h"
#include "CSasamiMidiScoreDlg.h"
#include "CSasamiSoftKey.h"
#include "CSasamiNotePaletteDlg.h"
#include "CSasamiLayoutPaletteDlg.h"
#include "CSasamiSimpleInputDlg.h"
#include "CSasamiStrumDlg.h"
#include "CSasamiNotePropsDlg.h"
#include "CSasamiVstPickDlg.h"
#include "CSasamiVstPartMenu.h"
#include "CSasamiTextDlg.h"
#include "CSasamiExcRpnDlg.h"
#include "CSasamiInsertFxDlg.h"
#include "CSasamiScoreArrange.h"
#include "CSasamiAutoArrange.h"
#include "CSasamiPianoRollDlg.h"
#include "CCustomPopupMenu.h"
#include "OfflineHelp.h"
#include "CSasamiCmdHelpDlg.h"
#include "PlayList.h"
#include "VstMidiEngine.h"
#include "SasamiToneNames.h"
#include "kb_sasami/source/sasami_write.h"
#include "kb_sasami/source/sasami_file.h"
#include "kb_sasami/source/sasami_midi.h"
#include "CSasamiMidiExportDlg.h"

void MmBindVstActiveSlot();

extern CPlayList* pl;

enum { kScPreviewTimer = 7101 };
enum { kScMetroTimer = 7102 };

/* 譜面2①: 音価・臨時記号・スナップ・ズーム ツールバーの動的コントロールID。 */
enum {
	IDC_SAE_DV_BASE  = 0x5F30,  /* 全/2/4/8/16/32 → +0..+5 */
	IDC_SAE_DV_DOT   = 0x5F40,
	IDC_SAE_DV_TRIP  = 0x5F41,
	IDC_SAE_DV_REST  = 0x5F42,
	IDC_SAE_DV_TIE   = 0x5F43,
	IDC_SAE_ACC_SHP  = 0x5F44,
	IDC_SAE_ACC_NAT  = 0x5F45,
	IDC_SAE_ACC_FLT  = 0x5F46,
	IDC_SAE_KEYSIG   = 0x5F47,
	IDC_SAE_SNAP     = 0x5F48,
	IDC_SAE_ZOOM     = 0x5F49,
	IDC_SAE_RANGEPLAY= 0x5F50,
	IDC_SAE_BARPREV  = 0x5F51,
	IDC_SAE_BARNEXT  = 0x5F52,
	IDC_SAE_BARGO    = 0x5F53,
	IDC_SAE_EDBAR    = 0x5F54,
	IDC_SAE_MUTE     = 0x5F55,
	IDC_SAE_SOLO     = 0x5F56,
	IDC_SAE_MORE     = 0x5F57,
	IDC_SAE_INFO     = 0x5F58,
	IDC_SAE_OUTLBL   = 0x5F59,
	IDC_SAE_OUT      = 0x5F5A,
	IDC_SAE_GSMAPLBL = 0x5F5B,
	IDC_SAE_GSMAP    = 0x5F5C,
	IDC_SAE_QK_LBL   = 0x5F5D,
	IDC_SAE_QK_VEL   = 0x5F5E,
	IDC_SAE_QK_GATE  = 0x5F5F,
	IDC_SAE_QK_PAN   = 0x5F60,
	IDC_SAE_QK_VOL   = 0x5F61,
	IDC_SAE_QK_APPLY = 0x5F62,
	IDC_SAE_QK_VELL  = 0x5F63,
	IDC_SAE_QK_GATEL = 0x5F64,
	IDC_SAE_QK_PANL  = 0x5F65,
	IDC_SAE_QK_VOLL  = 0x5F66,
};

static void ScMidiSetVstLabel(ScStaffUi* u, int part0, const wchar_t* path)
{
	if (!u || part0 < 0 || part0 >= 32) return;
	if (!path || !path[0]) {
		u->vstLabel[part0][0] = 0;
		u->vstIsVst3[part0] = 0;
		return;
	}
	const size_t n = wcslen(path);
	u->vstIsVst3[part0] = (n >= 5 && _wcsicmp(path + n - 5, L".vst3") == 0) ? 1 : 0;
	const wchar_t* base = wcsrchr(path, L'\\');
	if (!base) base = wcsrchr(path, L'/');
	base = base ? base + 1 : path;
	wcsncpy_s(u->vstLabel[part0], base, _TRUNCATE);
	wchar_t* dot = wcsrchr(u->vstLabel[part0], L'.');
	if (dot) *dot = 0;
	/* Kit plugs: auto/treble/grand → drum staff (C1 bottom) so octave-1 pads sit on lines. */
	if (u->clefAuto[part0] || u->clef[part0] == 0 || u->clef[part0] == 2) {
		const wchar_t* nm = u->vstLabel[part0];
		if (StrStrIW(nm, L"Groove") || StrStrIW(nm, L"Battery")
			|| StrStrIW(nm, L"Drum") || StrStrIW(nm, L"BFD")) {
			u->clef[part0] = 3;
			u->clefAuto[part0] = 0;
		}
	}
}


CSasamiMidiScoreDlg* CSasamiMidiScoreDlg::s_inst = NULL;

IMPLEMENT_DYNAMIC(CSasamiMidiScoreDlg, CCustomBlurDialogExBase)

CSasamiMidiScoreDlg::CSasamiMidiScoreDlg(CWnd* pParent)
	: CCustomBlurDialogExBase(CSasamiMidiScoreDlg::IDD, pParent)
	, m_curCh(0), m_placeRest(0), m_accidental(0), m_blankCur(NULL), m_sbDrag(0), m_sbDragScroll0(0), m_sbDragAnchor(0), m_bInLayout(FALSE), m_propMode(0)
	, m_pendingEdClosePart(0), m_pendingEdCloseProg(-1), m_pendingEdOpenPart(0)
	, m_clipN(0), m_clipBase(0), m_clipSpan(0), m_dragLastX(0), m_dragLastY(0), m_histDragPushed(0)
	, m_metroBeat(0), m_metroTimer(0), m_chromeDetail(0), m_outBusy(0), m_outSel(0)
	, m_qkShown(0), m_qkFill(0), m_qkVelDirty(0), m_qkGateDirty(0), m_qkPanDirty(0), m_qkVolDirty(0)
{
	m_drawCursors.pencil = NULL;
	m_drawCursors.line = NULL;
	m_drawCursors.curve = NULL;
	m_lastOut[0] = 0;
	m_autoPlug[0] = 0;
	m_lastHoverSt[0] = 0;
	ScMidiDocClear(&m_doc);
	m_doc.tempoT = 13000;
	ScStaffUiInit(&m_ui, SC_MIDI_CH, 0);
	ScScoreMidiInInit(&m_midiIn);
	ScScoreHistInit(&m_hist);
	ScPianoRollInit(&m_rollView);
}

CSasamiMidiScoreDlg::~CSasamiMidiScoreDlg()
{
	if (m_blankCur) { ::DestroyCursor(m_blankCur); m_blankCur = NULL; }
	ScStaffDrawCursorsFree(&m_drawCursors);
}

CSasamiMidiScoreDlg* CSasamiMidiScoreDlg::Instance() { return s_inst; }

void CSasamiMidiScoreDlg::OpenOwned(CWnd* owner)
{
	const int created = !(s_inst && ::IsWindow(s_inst->GetSafeHwnd()));
	if (!created) {
		CCC_PresentOwnedHelp(s_inst, owner ? owner : AfxGetMainWnd());
		s_inst->PullDocFromText();
		return;
	}
	s_inst = new CSasamiMidiScoreDlg(owner);
	CWnd* parent = AfxGetMainWnd();
	if (!parent) parent = owner;
	if (!	s_inst->Create(IDD_SASAMI_MIDI_SCORE, parent)) {
		delete s_inst;
		s_inst = NULL;
		AfxMessageBox(L"MIDI Score: Create() failed (check resource IDD_SASAMI_MIDI_SCORE).", MB_ICONERROR);
		return;
	}
	/* Paint the empty chrome first. Session compile and insert-FX load run after. */
	CCC_PresentOwnedHelp(s_inst, parent);
	s_inst->UpdateWindow();
	s_inst->PostMessage(WM_APP + 63, 0, 0);
}

void CSasamiMidiScoreDlg::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogExBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_SASAMI_MIDI_OPEN, m_btnOpen);
	DDX_Control(pDX, IDC_SASAMI_MIDI_SAVE, m_btnSave);
	DDX_Control(pDX, IDC_SASAMI_MIDI_NEW, m_btnNew);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PLAY, m_btnPlay);
	DDX_Control(pDX, IDC_SASAMI_MIDI_EXPORT, m_btnExport);
	DDX_Control(pDX, IDC_SASAMI_MIDI_HELP, m_btnHelp);
	DDX_Control(pDX, IDC_SASAMI_MIDI_TEMPO, m_btnTempo);
	DDX_Control(pDX, IDC_SASAMI_MIDI_TOOL_PENCIL, m_btnPencil);
	DDX_Control(pDX, IDC_SASAMI_MIDI_TOOL_ERASE, m_btnErase);
	DDX_Control(pDX, IDC_SASAMI_MIDI_TOOL_SEL, m_btnSel);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PAL, m_btnPal);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PROP_UPD, m_btnPropUpd);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PROP_NOTE, m_edNote);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PROP_GT, m_edGt);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PROP_VEL, m_edVel);
	DDX_Control(pDX, IDC_SASAMI_MIDI_CH, m_ch);
	DDX_Control(pDX, IDC_SASAMI_MIDI_STATUS, m_status);
	DDX_Control(pDX, IDC_SASAMI_STRIP_KIND0, m_stripKind0);
	DDX_Control(pDX, IDC_SASAMI_STRIP_KIND1, m_stripKind1);
	DDX_Control(pDX, IDC_SASAMI_STRIP_KIND2, m_stripKind2);
	DDX_Control(pDX, IDC_SASAMI_STRIP_DRAW, m_stripDraw);
	DDX_Control(pDX, IDC_SASAMI_STRIP_LANES, m_stripLanes);
	DDX_Control(pDX, IDC_SASAMI_STRIP_STEP, m_stripStep);
	DDX_Control(pDX, IDC_SASAMI_SCORE_HELPBAR, m_helpBar);
	DDX_Control(pDX, IDC_SASAMI_MIDI_MARK, m_btnMark);
	DDX_Control(pDX, IDC_SASAMI_MIDI_LOOPA, m_btnLoopA);
	DDX_Control(pDX, IDC_SASAMI_MIDI_LOOPB, m_btnLoopB);
	DDX_Control(pDX, IDC_SASAMI_MIDI_LOOPCLR, m_btnLoopClr);
	DDX_Control(pDX, IDC_SASAMI_MIDI_SHOWALL, m_btnShowAll);
	DDX_Control(pDX, IDC_SASAMI_MIDI_TEXT, m_btnText);
	DDX_Control(pDX, IDC_SASAMI_MIDI_FX, m_btnFx);
	DDX_Control(pDX, IDC_SASAMI_MIDI_INDEV, m_midiInDev);
	DDX_Control(pDX, IDC_SASAMI_MIDI_INCH, m_midiInCh);
	DDX_Control(pDX, IDC_SASAMI_MIDI_INMODE, m_midiInMode);
	DDX_Control(pDX, IDC_SASAMI_MIDI_ARR, m_btnArr);
	DDX_Control(pDX, IDC_SASAMI_MIDI_LAYOUT, m_btnLayout);
	DDX_Control(pDX, IDC_SASAMI_MIDI_CHORD, m_btnChord);
	DDX_Control(pDX, IDC_SASAMI_MIDI_PATT, m_btnPatt);
	DDX_Control(pDX, IDC_SASAMI_MIDI_ROLL, m_btnRoll);
	DDX_Control(pDX, IDC_SASAMI_MIDI_FOLLOW, m_follow);
}

BEGIN_MESSAGE_MAP(CSasamiMidiScoreDlg, CCustomBlurDialogExBase)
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
	ON_WM_KEYDOWN()
	ON_BN_CLICKED(IDC_SASAMI_MIDI_OPEN, OnBnClickedOpen)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_SAVE, OnBnClickedSave)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_NEW, OnBnClickedNew)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_PLAY, OnBnClickedPlay)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_EXPORT, OnBnClickedExport)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_HELP, OnBnClickedHelp)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_TEMPO, OnBnClickedTempo)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_TOOL_PENCIL, OnBnClickedPencil)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_TOOL_ERASE, OnBnClickedErase)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_TOOL_SEL, OnBnClickedSel)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_PAL, OnBnClickedPal)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_PROP_UPD, OnBnClickedPropUpd)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_MARK, OnBnClickedMark)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_LOOPA, OnBnClickedLoopA)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_LOOPB, OnBnClickedLoopB)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_LOOPCLR, OnBnClickedLoopClr)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_SHOWALL, OnBnClickedShowAll)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_TEXT, OnBnClickedText)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_FX, OnBnClickedFx)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_ARR, OnBnClickedArr)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_LAYOUT, OnBnClickedLayout)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_CHORD, OnBnClickedChord)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_PATT, OnBnClickedPatt)
	ON_BN_CLICKED(IDC_SASAMI_MIDI_ROLL, OnBnClickedRoll)
	ON_BN_CLICKED(0x5F21, OnBnClickedKey)
	ON_CBN_SELCHANGE(IDC_SASAMI_MIDI_CH, OnCbnSelchangeCh)
	ON_CBN_SELCHANGE(IDC_SASAMI_MIDI_INDEV, OnCbnMidiIn)
	ON_CBN_SELCHANGE(IDC_SASAMI_MIDI_INCH, OnCbnMidiIn)
	ON_CBN_SELCHANGE(IDC_SASAMI_MIDI_INMODE, OnCbnMidiIn)
	ON_CBN_SELCHANGE(IDC_SASAMI_MIDI_FOLLOW, OnCbnFollow)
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
	ON_CONTROL_RANGE(BN_CLICKED, IDC_SAE_DV_BASE, IDC_SAE_DV_BASE + 5, OnDurButton)
	ON_BN_CLICKED(IDC_SAE_DV_DOT, OnDvDot)
	ON_BN_CLICKED(IDC_SAE_DV_TRIP, OnDvTriplet)
	ON_BN_CLICKED(IDC_SAE_DV_REST, OnDvRest)
	ON_BN_CLICKED(IDC_SAE_DV_TIE, OnDvTie)
	ON_BN_CLICKED(IDC_SAE_ACC_SHP, OnAccSharp)
	ON_BN_CLICKED(IDC_SAE_ACC_NAT, OnAccNatural)
	ON_BN_CLICKED(IDC_SAE_ACC_FLT, OnAccFlat)
	ON_BN_CLICKED(IDC_SAE_KEYSIG, OnBnKeySig)
	ON_CBN_SELCHANGE(IDC_SAE_SNAP, OnCbnSnap)
	ON_CBN_SELCHANGE(IDC_SAE_ZOOM, OnCbnZoom)
	ON_CBN_SELCHANGE(IDC_SAE_OUT, OnCbnScoreOut)
	ON_CBN_SELCHANGE(IDC_SAE_GSMAP, OnCbnGsMap)
	ON_BN_CLICKED(IDC_SAE_RANGEPLAY, OnBnClickedRangePlay)
	ON_BN_CLICKED(IDC_SAE_BARPREV, OnBnClickedBarPrev)
	ON_BN_CLICKED(IDC_SAE_BARNEXT, OnBnClickedBarNext)
	ON_BN_CLICKED(IDC_SAE_BARGO, OnBnClickedBarGo)
	ON_BN_CLICKED(IDC_SAE_MUTE, OnBnClickedMute)
	ON_BN_CLICKED(IDC_SAE_SOLO, OnBnClickedSolo)
	ON_BN_CLICKED(IDC_SAE_MORE, OnBnClickedMore)
	ON_BN_CLICKED(IDC_SAE_QK_APPLY, OnQkApply)
	ON_CONTROL_RANGE(EN_CHANGE, IDC_SAE_QK_VEL, IDC_SAE_QK_VOL, OnQkEditChange)
	ON_MESSAGE(WM_SASAMI_PAL_DUR, OnPalDur)
	ON_MESSAGE(WM_SASAMI_PAL_QUERY_STATE, OnPalQueryState)
	ON_MESSAGE(WM_SASAMI_PAL_LAYOUT, OnPalLayout)
	ON_MESSAGE(WM_SASAMI_NOTE_PROPS, OnNoteProps)
	ON_MESSAGE(WM_SASAMI_EXC_RPN_CHANGED, OnExcRpnChanged)
	ON_MESSAGE(WM_SASAMI_INSERT_FX_CHANGED, OnInsertFxChanged)
	ON_MESSAGE(WM_APP + 61, OnDeferredInit)
	ON_MESSAGE(WM_APP + 63, OnDeferredSession)
	ON_MESSAGE(WM_APP + 62, OnDeferredPushText)
	ON_MESSAGE(WM_APP + 7204, OnDeferredOpenVst)
	ON_MESSAGE(WM_APP + 7206, OnDeferredProgLabels)
	ON_MESSAGE(WM_VST_LIVE_EDITOR_CLOSED, OnVstEditorClosed)
	ON_MESSAGE(WM_VST_LIVE_EDITOR_CLOSED_UI, OnVstEditorClosedUi)
	ON_MESSAGE(WM_SASAMI_SCORE_MIDI, OnScoreMidi)
END_MESSAGE_MAP()

void CSasamiMidiScoreDlg::ApplyLang()
{
	SetWindowText(LL14(L"SASAMI MIDI譜面", L"SASAMI MIDI Score", L"Partition MIDI SASAMI", L"Partitura MIDI SASAMI", L"Partitura MIDI SASAMI",
		L"SASAMI MIDI 악보", L"SASAMI MIDI 谱面", L"نتيجة SASAMI MIDI", L"Партитура SASAMI MIDI", L"SASAMI MIDI-Partitur",
		L"Partitura MIDI SASAMI", L"SASAMI MIDI-partituur", L"Partytura SASAMI MIDI", L"SASAMI MIDI Skor"));
	m_btnOpen.SetWindowText(LL14(L"開く", L"Open", L"Ouvrir", L"Apri", L"Abrir",
		L"열기", L"打开", L"فتح", L"Открыть", L"Öffnen", L"Abrir", L"Openen", L"Otwórz", L"Aç"));
	m_btnSave.SetWindowText(LL14(L"保存", L"Save", L"Enregistrer", L"Salva", L"Guardar",
		L"저장", L"保存", L"حفظ", L"Сохранить", L"Speichern", L"Salvar", L"Opslaan", L"Zapisz", L"Kaydet"));
	if (m_btnNew.GetSafeHwnd())
		m_btnNew.SetWindowText(LL14(L"新規", L"New", L"Nouveau", L"Nuovo", L"Nuevo",
			L"새로", L"新建", L"جديد", L"Новый", L"Neu", L"Novo", L"Nieuw", L"Nowy", L"Yeni"));
	m_btnPlay.SetWindowText(LL14(L"再生確認", L"Preview", L"Aperçu", L"Anteprima", L"Vista previa",
		L"미리듣기", L"试听", L"معاينة", L"Просмотр", L"Vorschau", L"Prévia", L"Voorbeeld", L"Podgląd", L"Önizle"));
	m_btnExport.SetWindowText(LL14(L"書き出し", L"Export", L"Exporter", L"Esporta", L"Exportar",
		L"내보내기", L"导出", L"تصدير", L"Экспорт", L"Exportieren", L"Exportar", L"Exporteren", L"Eksport", L"Dışa aktar"));
	m_btnHelp.SetWindowText(LL14(L"ヘルプ", L"Help", L"Aide", L"Guida", L"Ayuda",
		L"도움말", L"帮助", L"مساعدة", L"Справка", L"Hilfe", L"Ajuda", L"Help", L"Pomoc", L"Yardım"));
	m_btnTempo.SetWindowText(LL14(L"テンポ", L"Tempo", L"Tempo", L"Tempo", L"Tempo",
		L"템포", L"速度", L"إيقاع", L"Темп", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"Tempo"));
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
	m_btnShowAll.SetWindowText(L"32ch");
	if (m_btnText.GetSafeHwnd())
		m_btnText.SetWindowText(LL14(L"テキスト", L"Text", L"Texte", L"Testo", L"Texto",
			L"텍스트", L"文本", L"نص", L"Текст", L"Text", L"Texto", L"Tekst", L"Tekst", L"Metin"));
	if (m_btnFx.GetSafeHwnd())
		m_btnFx.SetWindowText(LL14(L"インサートFX", L"Insert FX", L"FX d’insertion", L"FX insert", L"FX de inserción",
			L"인서트 FX", L"插入FX", L"إدراج FX", L"Вставка FX", L"Insert-FX", L"FX de inserção", L"Insert-FX", L"FX wstawiania", L"Insert FX"));
	if (m_btnArr.GetSafeHwnd())
		m_btnArr.SetWindowText(LL14(L"アレンジ", L"Arrange", L"Arranger", L"Arrangia", L"Arreglar",
			L"어레인지", L"编曲", L"ترتيب", L"Аранжировка", L"Arrange", L"Arranjo", L"Arrangeren", L"Aranż", L"Aranje"));
	if (m_btnLayout.GetSafeHwnd())
		m_btnLayout.SetWindowText(LL14(L"譜表", L"Layout", L"Portée", L"Impaginazione", L"Diseño",
			L"보표", L"谱表", L"تخطيط", L"Партитура", L"Notation", L"Layout", L"Layout", L"Układ", L"Düzen"));
	if (m_btnChord.GetSafeHwnd())
		m_btnChord.SetWindowText(LL14(L"和音", L"Chord", L"Accord", L"Accordo", L"Acorde", L"화음", L"和弦", L"وتر", L"Аккорд", L"Akkord", L"Acorde", L"Akkoord", L"Akor", L"Akor"));
	if (m_btnPatt.GetSafeHwnd())
		m_btnPatt.SetWindowText(LL14(L"パターン", L"Pattern", L"Motif", L"Pattern", L"Patrón", L"패턴", L"型", L"نمط", L"Паттерн", L"Muster", L"Padrão", L"Patroon", L"Wzorzec", L"Desen"));
	if (m_btnRoll.GetSafeHwnd())
		m_btnRoll.SetWindowText(LL14(L"ピアノロール", L"Piano roll", L"Piano roll", L"Piano roll", L"Piano roll",
			L"피아노 롤", L"钢琴卷帘", L"رول البيانو", L"Пианоролл", L"Klavierrolle", L"Piano roll", L"Piano-roll", L"Rolka", L"Piyano rulosu"));
	if (m_btnRangePlay.GetSafeHwnd())
		m_btnRangePlay.SetWindowText(LL14(L"範囲再生", L"Range", L"Plage", L"Intervallo", L"Rango",
			L"범위재생", L"范围试听", L"نطاق", L"Диапазон", L"Bereich", L"Intervalo", L"Bereik", L"Zakres", L"Aralık"));
	if (m_btnBarPrev.GetSafeHwnd()) m_btnBarPrev.SetWindowText(L"<");
	if (m_btnBarNext.GetSafeHwnd()) m_btnBarNext.SetWindowText(L">");
	if (m_btnBarGo.GetSafeHwnd())
		m_btnBarGo.SetWindowText(LL14(L"小節へ", L"Go bar", L"Mesure", L"Battuta", L"Compás",
			L"마디로", L"到小节", L"مازورة", L"К такту", L"Zum Takt", L"Ao compasso", L"Naar maat", L"Do taktu", L"Ölçüye"));
	if (m_btnMute.GetSafeHwnd())
		m_btnMute.SetWindowText(LL14(L"ミュート", L"Mute", L"Muet", L"Muto", L"Mute",
			L"뮤트", L"静音", L"كتم", L"Мьют", L"Stumm", L"Mudo", L"Dempen", L"Wycisz", L"Sessiz"));
	if (m_btnSolo.GetSafeHwnd())
		m_btnSolo.SetWindowText(LL14(L"ソロ", L"Solo", L"Solo", L"Solo", L"Solo",
			L"솔로", L"独奏", L"منفرد", L"Соло", L"Solo", L"Solo", L"Solo", L"Solo", L"Solo"));
	if (m_btnMore.GetSafeHwnd())
		m_btnMore.SetWindowText(m_chromeDetail
			? LL14(L"詳細▲", L"More ▲", L"Plus ▲", L"Altro ▲", L"Más ▲", L"상세▲", L"详细▲", L"المزيد▲", L"Ещё▲", L"Mehr▲", L"Mais▲", L"Meer▲", L"Więcej▲", L"Daha▲")
			: LL14(L"詳細▼", L"More ▼", L"Plus ▼", L"Altro ▼", L"Más ▼", L"상세▼", L"详细▼", L"المزيد▼", L"Ещё▼", L"Mehr▼", L"Mais▼", L"Meer▼", L"Więcej▼", L"Daha▼"));
	if (m_qkVelL.GetSafeHwnd())
		m_qkVelL.SetWindowText(LL14(L"強さ", L"Vel", L"Vel", L"Vel", L"Vel", L"세기", L"力度", L"قوة", L"Сила", L"Stärke", L"Vel", L"Sterkte", L"Siła", L"Güç"));
	if (m_qkGateL.GetSafeHwnd())
		m_qkGateL.SetWindowText(LL14(L"長さ%", L"Gate", L"Durée", L"Durata", L"Duración", L"길이", L"长度", L"مدة", L"Длина", L"Länge", L"Duração", L"Duur", L"Długość", L"Süre"));
	if (m_qkPanL.GetSafeHwnd())
		m_qkPanL.SetWindowText(LL14(L"パン", L"Pan", L"Pan", L"Pan", L"Pan", L"팬", L"声像", L"تموضع", L"Пан", L"Pan", L"Pan", L"Pan", L"Pan", L"Pan"));
	if (m_qkVolL.GetSafeHwnd())
		m_qkVolL.SetWindowText(LL14(L"音量", L"Vol", L"Vol", L"Vol", L"Vol", L"음량", L"音量", L"صوت", L"Громк.", L"Laut", L"Vol", L"Vol", L"Głośn.", L"Ses"));
	if (m_qkApply.GetSafeHwnd())
		m_qkApply.SetWindowText(LL14(L"適用", L"Apply", L"OK", L"OK", L"OK", L"적용", L"应用", L"تطبيق", L"OK", L"OK", L"OK", L"OK", L"OK", L"Uygula"));
	/* 譜面2①: ツールバーの言語化。音価/臨時記号は記号固定、休符/タイ/調号は言語化。 */
	if (m_dvRest.GetSafeHwnd())
		m_dvRest.SetWindowText(LL14(L"休", L"R", L"S", L"P", L"S", L"쉼", L"休", L"سك", L"П", L"P", L"P", L"R", L"P", L"S"));
	if (m_dvTie.GetSafeHwnd())
		m_dvTie.SetWindowText(L"\u2040");
	if (m_btnKeySig.GetSafeHwnd())
		m_btnKeySig.SetWindowText(LL14(L"調号", L"Key", L"Clé", L"Chiave", L"Clave", L"조표", L"调号", L"مفتاح", L"Ключ", L"Tonart", L"Clave", L"Sleutel", L"Tonacja", L"Anahtar"));
	if (m_snap.GetSafeHwnd()) {
		const int keep = m_snap.GetCurSel();
		m_snap.ResetContent();
		m_snap.AddString(LL14(L"スナップ:音価", L"Snap: note", L"Aimant: note", L"Aggancio: nota", L"Ajuste: nota", L"스냅:음가", L"吸附:音符", L"محاذاة: نغمة", L"Привязка: нота", L"Raster: Note", L"Ajuste: nota", L"Snap: noot", L"Przyciągaj: nuta", L"Yapış: nota"));
		m_snap.AddString(LL14(L"スナップ:1/16", L"Snap: 1/16", L"Aimant: 1/16", L"Aggancio: 1/16", L"Ajuste: 1/16", L"스냅:1/16", L"吸附:1/16", L"محاذاة: 1/16", L"Привязка: 1/16", L"Raster: 1/16", L"Ajuste: 1/16", L"Snap: 1/16", L"Przyciągaj: 1/16", L"Yapış: 1/16"));
		m_snap.SetCurSel(keep >= 0 ? keep : (m_ui.snapFit ? 0 : 1));
	}
	if (m_zoom.GetSafeHwnd()) {
		const int keep = m_zoom.GetCurSel();
		m_zoom.ResetContent();
		static const wchar_t* zl[] = { L"50%", L"75%", L"100%", L"150%", L"200%", L"300%" };
		for (int i = 0; i < 6; i++) m_zoom.AddString(zl[i]);
		m_zoom.AddString(LL14(L"最大", L"Max", L"Max", L"Max", L"Máx", L"최대", L"最大", L"الأقصى", L"Макс", L"Max", L"Máx", L"Max", L"Maks", L"Maks"));
		m_zoom.SetCurSel(keep >= 0 ? keep : 2);
	}
	if (m_stripLanes.GetSafeHwnd())
		SyncStripCombos();
	SyncMidiInCombos();
	SyncDurToolbar();
	UpdateHelpBar();
}

static void MidiScorePumpThunk(void* ctx)
{
	CSasamiMidiScoreDlg* d = (CSasamiMidiScoreDlg*)ctx;
	if (d && ::IsWindow(d->GetSafeHwnd()))
		d->PumpPreviewTick();
}

BOOL CSasamiMidiScoreDlg::OnInitDialog()
{
	CCustomBlurDialogExBase::OnInitDialog();
	s_inst = this;
	ScStaffSetPreviewPump(MidiScorePumpThunk, this);
	ModifyStyle(0, WS_CLIPCHILDREN);
	EnableAero(FALSE);
	/* 子を作っている最中に描くと、字の無いボタンが見えたまま固まる。 */
	::SendMessage(m_hWnd, WM_SETREDRAW, FALSE, 0);

	auto flatBtn = [](CCustomStandardButton& b) {
		if (!b.GetSafeHwnd()) return;
		b.SetAeroMode(FALSE);
		b.SetFlat(TRUE);
	};
	flatBtn(m_btnOpen); flatBtn(m_btnSave); flatBtn(m_btnNew); flatBtn(m_btnPlay); flatBtn(m_btnExport);
	flatBtn(m_btnHelp); flatBtn(m_btnTempo); flatBtn(m_btnPencil); flatBtn(m_btnErase);
	flatBtn(m_btnSel); flatBtn(m_btnPal); flatBtn(m_btnPropUpd); flatBtn(m_btnMark);
	flatBtn(m_btnLoopA); flatBtn(m_btnLoopB); flatBtn(m_btnLoopClr); flatBtn(m_btnShowAll);
	if (m_btnText.GetSafeHwnd()) flatBtn(m_btnText);
	if (m_btnFx.GetSafeHwnd()) flatBtn(m_btnFx);
	if (m_btnArr.GetSafeHwnd()) flatBtn(m_btnArr);
	if (m_btnLayout.GetSafeHwnd()) flatBtn(m_btnLayout);
	if (m_btnChord.GetSafeHwnd()) flatBtn(m_btnChord);
	if (m_btnPatt.GetSafeHwnd()) flatBtn(m_btnPatt);
	if (m_btnRoll.GetSafeHwnd()) flatBtn(m_btnRoll);
	if (!m_btnKey.GetSafeHwnd())
		m_btnKey.Create(L"鍵盤", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, CRect(0, 0, 64, 28), this, 0x5F21);
	flatBtn(m_btnKey);
	if (m_btnRangePlay.GetSafeHwnd()) flatBtn(m_btnRangePlay);
	if (m_btnBarPrev.GetSafeHwnd()) flatBtn(m_btnBarPrev);
	if (m_btnBarNext.GetSafeHwnd()) flatBtn(m_btnBarNext);
	if (m_btnBarGo.GetSafeHwnd()) flatBtn(m_btnBarGo);
	if (m_btnMute.GetSafeHwnd()) flatBtn(m_btnMute);
	if (m_btnSolo.GetSafeHwnd()) flatBtn(m_btnSolo);
	if (m_btnMore.GetSafeHwnd()) flatBtn(m_btnMore);
	/* Score tool icons (embedded res\\ui_score / ui_ctl / ui_icons). */
	if (m_btnOpen.GetSafeHwnd()) m_btnOpen.SetIcon(IDI_UI_FOLDER);
	if (m_btnSave.GetSafeHwnd()) m_btnSave.SetIcon(IDI_UI_FILE);
	if (m_btnNew.GetSafeHwnd()) m_btnNew.SetIcon(IDI_CTL_PLUS);
	if (m_btnPencil.GetSafeHwnd()) m_btnPencil.SetIcon(IDI_SCORE_PENCIL);
	if (m_btnErase.GetSafeHwnd()) m_btnErase.SetIcon(IDI_SCORE_ERASE);
	if (m_btnSel.GetSafeHwnd()) m_btnSel.SetIcon(IDI_CTL_SEARCH);
	if (m_btnPal.GetSafeHwnd()) m_btnPal.SetIcon(IDI_SCORE_NOTE_Q);
	if (m_btnTempo.GetSafeHwnd()) m_btnTempo.SetIcon(IDI_UI_MUSIC);
	if (m_btnPlay.GetSafeHwnd()) m_btnPlay.SetIcon(IDI_CTL_PLAY);
	if (m_btnExport.GetSafeHwnd()) m_btnExport.SetIcon(IDI_UI_EXPORT);
	if (m_btnHelp.GetSafeHwnd()) m_btnHelp.SetIcon(IDI_UI_HELP);
	m_edNote.SetAeroMode(FALSE);
	m_edGt.SetAeroMode(FALSE);
	m_edVel.SetAeroMode(FALSE);
	m_ch.SetAeroMode(FALSE);
	m_status.SetAeroMode(FALSE);
	m_stripKind0.SetAeroMode(FALSE);
	m_stripKind1.SetAeroMode(FALSE);
	m_stripKind2.SetAeroMode(FALSE);
	m_stripDraw.SetAeroMode(FALSE);
	m_stripLanes.SetAeroMode(FALSE);
	if (m_stripStep.GetSafeHwnd()) m_stripStep.SetAeroMode(FALSE);
	auto mkStripHgt = [&](CCustomComboBox& cb, int id) {
		if (!cb.GetSafeHwnd())
			cb.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
				CRect(0, 0, 44, 28), this, id);
		cb.SetAeroMode(FALSE);
	};
	mkStripHgt(m_stripHgt0, IDC_SASAMI_STRIP_HGT0);
	mkStripHgt(m_stripHgt1, IDC_SASAMI_STRIP_HGT1);
	mkStripHgt(m_stripHgt2, IDC_SASAMI_STRIP_HGT2);
	if (m_midiInDev.GetSafeHwnd()) m_midiInDev.SetAeroMode(FALSE);
	if (m_midiInCh.GetSafeHwnd()) m_midiInCh.SetAeroMode(FALSE);
	if (m_midiInMode.GetSafeHwnd()) m_midiInMode.SetAeroMode(FALSE);
	if (m_follow.GetSafeHwnd()) m_follow.SetAeroMode(FALSE);
	if (m_helpBar.GetSafeHwnd()) m_helpBar.SetAeroMode(FALSE);

	/* 譜面2①: 音価・臨時記号・スナップ・ズーム ツールバー（動的生成・CCustom）。 */
	auto mkTB = [&](CCustomStandardButton& b, int id, const wchar_t* txt) {
		if (!b.GetSafeHwnd())
			b.Create(txt, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, CRect(0, 0, 30, 28), this, id);
		b.SetWindowText(txt);
		b.SetAeroMode(FALSE); b.SetFlat(TRUE);
	};
	mkTB(m_dvWhole, IDC_SAE_DV_BASE + 0, L"1");
	mkTB(m_dvHalf, IDC_SAE_DV_BASE + 1, L"2");
	mkTB(m_dvQuarter, IDC_SAE_DV_BASE + 2, L"4");
	mkTB(m_dv8, IDC_SAE_DV_BASE + 3, L"8");
	mkTB(m_dv16, IDC_SAE_DV_BASE + 4, L"16");
	mkTB(m_dv32, IDC_SAE_DV_BASE + 5, L"32");
	mkTB(m_dvDot, IDC_SAE_DV_DOT, L".");
	mkTB(m_dvTriplet, IDC_SAE_DV_TRIP, L"3");
	mkTB(m_dvRest, IDC_SAE_DV_REST, L"R");
	mkTB(m_dvTie, IDC_SAE_DV_TIE, L"\u2040");       /* ⁀ tie */
	mkTB(m_accSharp, IDC_SAE_ACC_SHP, L"\u266F");   /* ♯ */
	mkTB(m_accNatural, IDC_SAE_ACC_NAT, L"\u266E"); /* ♮ */
	mkTB(m_accFlat, IDC_SAE_ACC_FLT, L"\u266D");    /* ♭ */
	mkTB(m_btnKeySig, IDC_SAE_KEYSIG, L"\u266F\u266D");
	if (!m_snap.GetSafeHwnd())
		m_snap.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
			CRect(0, 0, 96, 28), this, IDC_SAE_SNAP);
	m_snap.SetAeroMode(FALSE);
	if (!m_zoom.GetSafeHwnd())
		m_zoom.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
			CRect(0, 0, 96, 28), this, IDC_SAE_ZOOM);
	m_zoom.SetAeroMode(FALSE);
	if (!m_outLbl.GetSafeHwnd())
		m_outLbl.Create(LL14(L"音源", L"Output", L"Sortie", L"Uscita", L"Salida",
			L"음원", L"音源", L"الخرج", L"Выход", L"Ausgang", L"Saída", L"Uitgang", L"Wyjście", L"Çıkış"),
			WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_LEFT | SS_ENDELLIPSIS,
			CRect(0, 0, 48, 20), this, IDC_SAE_OUTLBL);
	m_outLbl.SetAeroMode(FALSE);
	m_outLbl.SetKeepFontHeight(TRUE);
	m_outLbl.SetSolidFill(TRUE, COLOR_DIALOG_BG);
	if (!m_out.GetSafeHwnd())
		m_out.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
			CRect(0, 0, 140, 24), this, IDC_SAE_OUT);
	m_out.SetAeroMode(FALSE);
	m_out.ResetContent();
	m_out.AddString(LL14(L"未接続", L"Not connected", L"Non connecté", L"Non collegato", L"Sin conexión",
		L"미연결", L"未连接", L"غير متصل", L"Не подключено", L"Nicht verbunden", L"Desligado", L"Niet verbonden", L"Niepołączone", L"Bağlı değil"));
	m_out.AddString(L"GS VST");
	m_out.AddString(L"XG VST");
	m_out.AddString(L"fm midi");
	m_out.AddString(L"MIDI Mapper");
	m_out.SetCurSel(0);
	m_outSel = 0;
	ScStaffSetScoreOut(SC_OUT_NONE);
	if (!m_gsMapLbl.GetSafeHwnd())
		m_gsMapLbl.Create(LL14(L"モード", L"Mode", L"Mode", L"Modo", L"Modo",
			L"모드", L"模式", L"الوضع", L"Режим", L"Modus", L"Modo", L"Modus", L"Tryb", L"Mod"),
			WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_LEFT | SS_ENDELLIPSIS,
			CRect(0, 0, 48, 20), this, IDC_SAE_GSMAPLBL);
	m_gsMapLbl.SetAeroMode(FALSE);
	m_gsMapLbl.SetKeepFontHeight(TRUE);
	m_gsMapLbl.SetSolidFill(TRUE, COLOR_DIALOG_BG);
	if (!m_gsMap.GetSafeHwnd())
		m_gsMap.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
			CRect(0, 0, 140, 24), this, IDC_SAE_GSMAP);
	m_gsMap.SetAeroMode(FALSE);
	m_gsMap.ResetContent();
	m_gsMap.AddString(LL14(L"自動", L"Auto", L"Auto", L"Auto", L"Auto",
		L"자동", L"自动", L"تلقائي", L"Авто", L"Auto", L"Auto", L"Auto", L"Auto", L"Otomatik"));
	m_gsMap.AddString(L"SC-55");
	m_gsMap.AddString(L"SC-88");
	m_gsMap.AddString(L"SC-88Pro");
	m_gsMap.AddString(L"SC-8820/8850");
	m_gsMap.AddString(L"XG");
	m_gsMap.SetCurSel(m_doc.gsMap >= 0 && m_doc.gsMap <= 5 ? m_doc.gsMap : 0);

	/* 譜面UX: 範囲再生・小節ジャンプ・Mute/Solo・詳細パネル・情報バー */
	auto mkNav = [&](CCustomStandardButton& b, int id, const wchar_t* txt) {
		if (!b.GetSafeHwnd())
			b.Create(txt, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, CRect(0, 0, 48, 28), this, id);
		b.SetAeroMode(FALSE); b.SetFlat(TRUE);
	};
	mkNav(m_btnRangePlay, IDC_SAE_RANGEPLAY, L"Range");
	mkNav(m_btnBarPrev, IDC_SAE_BARPREV, L"<");
	mkNav(m_btnBarNext, IDC_SAE_BARNEXT, L">");
	mkNav(m_btnBarGo, IDC_SAE_BARGO, L"Go");
	mkNav(m_btnMute, IDC_SAE_MUTE, L"M");
	mkNav(m_btnSolo, IDC_SAE_SOLO, L"S");
	mkNav(m_btnMore, IDC_SAE_MORE, L"...");
	if (!m_edBar.GetSafeHwnd())
		m_edBar.Create(WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL, CRect(0, 0, 40, 22), this, IDC_SAE_EDBAR);
	m_edBar.SetAeroMode(FALSE);
	m_edBar.SetWindowText(L"1");
	if (!m_infoBar.GetSafeHwnd())
		m_infoBar.Create(L"", WS_CHILD | WS_VISIBLE, CRect(0, 0, 10, 10), this, IDC_SAE_INFO);
	m_infoBar.SetAeroMode(FALSE);
	{
		auto mkLab = [&](CCustomStatic& s, int id) {
			if (!s.GetSafeHwnd())
				s.Create(L"", WS_CHILD | WS_CLIPSIBLINGS | SS_RIGHT | SS_CENTERIMAGE,
					CRect(0, 0, 40, 18), this, id);
			s.SetAeroMode(FALSE);
			s.SetKeepFontHeight(TRUE);
			s.SetSolidFill(TRUE, COLOR_DIALOG_BG);
			s.ShowWindow(SW_HIDE);
		};
		auto mkEd = [&](CCustomEdit& e, int id) {
			if (!e.GetSafeHwnd())
				e.Create(WS_CHILD | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER,
					CRect(0, 0, 40, 20), this, id);
			e.SetAeroMode(FALSE);
			e.ShowWindow(SW_HIDE);
		};
		mkLab(m_qkLbl, IDC_SAE_QK_LBL);
		m_qkLbl.ModifyStyle(SS_RIGHT, SS_LEFT);
		mkLab(m_qkVelL, IDC_SAE_QK_VELL);
		mkEd(m_qkVel, IDC_SAE_QK_VEL);
		mkLab(m_qkGateL, IDC_SAE_QK_GATEL);
		mkEd(m_qkGate, IDC_SAE_QK_GATE);
		mkLab(m_qkPanL, IDC_SAE_QK_PANL);
		mkEd(m_qkPan, IDC_SAE_QK_PAN);
		mkLab(m_qkVolL, IDC_SAE_QK_VOLL);
		mkEd(m_qkVol, IDC_SAE_QK_VOL);
		if (!m_qkApply.GetSafeHwnd())
			m_qkApply.Create(L"適用", WS_CHILD | BS_PUSHBUTTON, CRect(0, 0, 52, 22), this, IDC_SAE_QK_APPLY);
		m_qkApply.SetAeroMode(FALSE);
		m_qkApply.SetFlat(TRUE);
		m_qkApply.ShowWindow(SW_HIDE);
	}

	ApplyLang();
	RefreshChComboLabels();
	if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(0);
	m_edNote.SetWindowText(L"");
	m_edGt.SetWindowText(L"100");
	m_edVel.SetWindowText(L"100");
	m_status.SetWindowText(LL14(
		L"左の「音色」で音源。1〜7で長さ。Spaceで再生。",
		L"Tone row picks the instrument. Click the staff for notes. Space plays.",
		L"Ligne Timbre = instrument. Clic sur la portée. Espace = lecture.",
		L"Riga Timbro = strumento. Clic sul pentagramma. Spazio = play.",
		L"Fila Timbre = instrumento. Clic en el pentagrama. Espacio = play.",
		L"왼쪽 「음색」이 음원. 보표에 음표. Space로 재생.",
		L"左侧「音色」选音源。五线放音符。Space 播放。",
		L"صف الطابع يختار الآلة. انقر المدرج. Space للتشغيل.",
		L"Строка «Тембр» — инструмент. Клик по стану. Space — игра.",
		L"Zeile Klang wählt das Instrument. Notensystem klicken. Leertaste spielt.",
		L"Linha Timbre escolhe o instrumento. Clique na pauta. Espaço toca.",
		L"Rij Klank kiest het instrument. Klik de notenbalk. Spatie speelt.",
		L"Wiersz Barwa wybiera instrument. Klik na pięciolinii. Spacja gra.",
		L"Tını satırı enstrümanı seçer. Portede tıkla. Space çalar."));
	ScStaffLoadPartStrip(&m_ui, m_curCh);
	SyncStripCombos();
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
	UpdateNoteCursor();
	ScStaffDrawCursorsInit(&m_drawCursors);
	RefreshStrip();
	RestoreUiGeom();
	LayoutChrome();
	RefreshPartEnabled();
	UpdateHelpBar();
	::SendMessage(m_hWnd, WM_SETREDRAW, TRUE, 0);
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
	return TRUE;
}

BOOL CSasamiMidiScoreDlg::PreTranslateMessage(MSG* pMsg)
{
	if (m_tooltip.GetSafeHwnd())
		m_tooltip.RelayEvent(pMsg);
	if (pMsg->message == WM_KEYDOWN && m_edBar.GetSafeHwnd()
		&& pMsg->hwnd == m_edBar.GetSafeHwnd()
		&& pMsg->wParam == VK_RETURN) {
		OnBnClickedBarGo();
		return TRUE;
	}
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN) {
		HWND h = pMsg->hwnd;
		if (h && (h == m_qkVel.GetSafeHwnd() || h == m_qkGate.GetSafeHwnd()
			|| h == m_qkPan.GetSafeHwnd() || h == m_qkVol.GetSafeHwnd())) {
			ApplyQuickBar();
			return TRUE;
		}
	}
	if (pMsg->message == WM_KEYDOWN) {
		const int ctrlNow = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
		const int arrow = (pMsg->wParam == VK_UP || pMsg->wParam == VK_DOWN
			|| pMsg->wParam == VK_LEFT || pMsg->wParam == VK_RIGHT);
		if (pMsg->wParam == VK_SPACE || pMsg->wParam == VK_HOME
			|| pMsg->wParam == VK_PRIOR || pMsg->wParam == VK_NEXT
			|| pMsg->wParam == VK_END || pMsg->wParam == VK_TAB
			|| pMsg->wParam == VK_OEM_4 || pMsg->wParam == VK_OEM_6
			|| (!ctrlNow && (pMsg->wParam == 'Q' || pMsg->wParam == 'q'
				|| pMsg->wParam == 'M' || pMsg->wParam == 'm'
				|| pMsg->wParam == 'S' || pMsg->wParam == 's'
				|| pMsg->wParam == 'G' || pMsg->wParam == 'g'))
			|| (ctrlNow && (pMsg->wParam == 'G' || pMsg->wParam == 'g'))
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

void CSasamiMidiScoreDlg::OnCbnPasteMode()
{
	m_ui.pasteInsert = (m_pasteMode.GetCurSel() == 1) ? 1 : 0;
}

void CSasamiMidiScoreDlg::SetupTooltips()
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
	tip(m_btnOpen, LL14(L"曲ファイル（MPY/MPW/MML/MIDI）を開きます", L"Open song file (MPY/MPW/MML/MIDI)", L"Ouvrir un fichier (MPY/MPW/MML/MIDI)", L"Apri file (MPY/MPW/MML/MIDI)", L"Abrir archivo (MPY/MPW/MML/MIDI)",
		L"곡 파일(MPY/MPW/MML/MIDI) 열기", L"打开乐曲文件（MPY/MPW/MML/MIDI）", L"فتح ملف (MPY/MPW/MML/MIDI)", L"Открыть файл (MPY/MPW/MML/MIDI)", L"Songdatei öffnen (MPY/MPW/MML/MIDI)", L"Abrir arquivo (MPY/MPW/MML/MIDI)", L"Bestand openen (MPY/MPW/MML/MIDI)", L"Otwórz plik (MPY/MPW/MML/MIDI)", L"Dosya aç (MPY/MPW/MML/MIDI)"));
	tip(m_btnSave, LL14(L"現在の譜面を .mpw2 / .mpsmv 形式で保存します（VST設定込み）", L"Save score as .mpw2 / .mpsmv (includes VST binds)", L"Enregistrer .mpw2 / .mpsmv", L"Salva .mpw2 / .mpsmv", L"Guardar .mpw2 / .mpsmv",
		L".mpw2 / .mpsmv로 저장", L"另存为 .mpw2 / .mpsmv", L"حفظ .mpw2 / .mpsmv", L"Сохранить .mpw2 / .mpsmv", L"Speichern als .mpw2 / .mpsmv", L"Salvar .mpw2 / .mpsmv", L"Opslaan als .mpw2 / .mpsmv", L"Zapisz jako .mpw2 / .mpsmv", L".mpw2 / .mpsmv kaydet"));
	tip(m_btnNew, LL14(L"新しい白紙の譜面を作ります（譜面とテキストを初期化）", L"New — clear score and text session", L"Nouveau — effacer", L"Nuovo — svuota", L"Nuevo — limpiar",
		L"새로 — 악보/텍스트 지우기", L"新建 — 清空谱面与文本", L"جديد — مسح", L"Новый — очистить", L"Neu — leeren", L"Novo — limpar", L"Nieuw — wissen", L"Nowy — wyczyść", L"Yeni — temizle"));
	tip(m_outLbl, LL14(L"プレビュー再生に使う音源を選びます。最初は未接続です（GS/XG は設定の VST を全32chへ自動割当）", L"Preview output. Starts disconnected. GS/XG assigns the configured VST to all 32 parts", L"Sortie d'aperçu", L"Uscita anteprima", L"Salida de vista previa",
		L"미리듣기 음원 선택", L"选择试听音源", L"خرج المعاينة", L"Выход превью", L"Vorschau-Ausgang", L"Saída da prévia", L"Uitgang voorbeeld", L"Wyjście podglądu", L"Önizleme çıkışı"));
	tip(m_out, LL14(L"再生する音源: 未接続 / GS VST / XG VST / fm midi / MIDI Mapper", L"Playback synth: Not connected / GS VST / XG VST / fm midi / MIDI Mapper", L"Synthé: Non connecté / GS / XG / fm midi / MIDI Mapper", L"Synth: Non collegato / GS / XG / fm midi / MIDI Mapper", L"Sinte: Sin conexión / GS / XG / fm midi / MIDI Mapper",
		L"음원: 미연결 / GS VST / XG VST / fm midi / MIDI Mapper", L"音源：未连接 / GS VST / XG VST / fm midi / MIDI Mapper", L"غير متصل / GS VST / XG VST / fm midi / MIDI Mapper", L"Не подключено / GS VST / XG VST / fm midi / MIDI Mapper", L"Nicht verbunden / GS VST / XG VST / fm midi / MIDI Mapper", L"Desligado / GS VST / XG VST / fm midi / MIDI Mapper", L"Niet verbonden / GS VST / XG VST / fm midi / MIDI Mapper", L"Niepołączone / GS VST / XG VST / fm midi / MIDI Mapper", L"Bağlı değil / GS VST / XG VST / fm midi / MIDI Mapper"));
	tip(m_gsMapLbl, LL14(L"音源規格モード（GS SC-88 / SC-88Pro / XG / GM2 等）を切り替えます", L"Synth standard / tone map mode (GS SC-88 / SC-88Pro / XG / GM2 etc.)", L"Mode banque de sons", L"Modalità mappa timbri", L"Modo mapa de tonos",
		L"음원 규격 모드 (GS/XG/GM2 등)", L"音色映射模式（GS/XG/GM2等）", L"وضع خريطة الأصوات", L"Режим карты тембров", L"Klangkarten-Modus", L"Modo mapa de timbres", L"Klankkaart-modus", L"Tryb mapy barw", L"Ses haritası modu"));
	tip(m_gsMap, LL14(L"音色マップ切替: 音源に合わせた音色名とバンク番号を使います", L"Select tone map (GM / GS SC-55 / SC-88 / SC-88Pro / XG etc.)", L"Sélectionner la banque de sons", L"Seleziona mappa timbri", L"Seleccionar mapa de tonos",
		L"음원 규격에 맞는 음색 맵을 선택합니다", L"选择匹配音源的音色表", L"اختر خريطة الأصوات", L"Выбор карты тембров", L"Klangkarte wählen", L"Escolher mapa de timbres", L"Klankkaart kiezen", L"Wybierz mapę barw", L"Ses haritasını seç"));
	tip(m_btnPlay, LL14(L"赤いマーカー位置から曲を再生／停止します（Spaceキーでも操作可能）", L"Play or stop preview from the red marker (Space)", L"Lecture/arrêt depuis le marqueur (Espace)", L"Play/stop dal marcatore (Spazio)", L"Reproducir/detener desde marcador (Espacio)",
		L"마커부터 재생/정지 (Space)", L"从红标记播放/停止（Space）", L"تشغيل/إيقاف من العلامة (Space)", L"Старт/стоп с маркера (Space)", L"Ab Markierung abspielen/stoppen (Leertaste)", L"Tocar/parar do marcador (Espaço)", L"Afspelen/stoppen vanaf markering (Spatie)", L"Odtwórz/zatrzymaj od znacznika (Spacja)", L"İşaretten çal/dur (Space)"));
	tip(m_btnRangePlay, LL14(L"選択中の範囲（未選択なら今いる小節）だけを全パートですぐ試聴します（Shift+Space）", L"Instant preview of selected range or current bar across all parts (Shift+Space)", L"Aperçu plage immédiat (Shift+Espace)", L"Anteprima intervallo (Shift+Spazio)", L"Vista previa de rango (Shift+Espacio)",
		L"선택 범위(또는 현재 마디) 즉시 재생 (Shift+Space)", L"就地试听选区或当前小节（Shift+Space）", L"معاينة النطاق (Shift+Space)", L"Превью диапазона (Shift+Space)", L"Bereich sofort anhören (Umschalt+Leer)", L"Prévia do intervalo (Shift+Espaço)", L"Bereik direct afspelen (Shift+Spatie)", L"Podgląd zakresu (Shift+Spacja)", L"Aralık önizleme (Shift+Space)"));
	tip(m_btnLoopA, LL14(L"繰り返し再生の開始位置（A点）を今のマーカー位置に設定します", L"Set A-B repeat loop start (point A) at the current marker", L"Définir début boucle A", L"Imposta inizio loop A", L"Fijar inicio bucle A",
		L"반복 재생 시작(A) 위치 설정", L"将当前标记设为循环起点 A", L"تعيين بداية الحلقة A", L"Задать начало цикла A", L"Schleifenstart A setzen", L"Definir início loop A", L"Lusbegin A instellen", L"Ustaw początek pętli A", L"Döngü başlangıcı A"));
	tip(m_btnLoopB, LL14(L"繰り返し再生の終了位置（B点）を今のマーカー位置に設定します", L"Set A-B repeat loop end (point B) at the current marker", L"Définir fin boucle B", L"Imposta fine loop B", L"Fijar fin bucle B",
		L"반복 재생 끝(B) 위치 설정", L"将当前标记设为循环终点 B", L"تعيين نهاية الحلقة B", L"Задать конец цикла B", L"Schleifenende B setzen", L"Definir fim loop B", L"Luseinde B instellen", L"Ustaw koniec pętli B", L"Döngü sonu B"));
	tip(m_btnLoopClr, LL14(L"設定した A-B 繰り返し再生区間を解除します", L"Clear A-B repeat loop range", L"Effacer la boucle A-B", L"Cancella loop A-B", L"Borrar bucle A-B",
		L"A-B 반복 구간 해제", L"清除 A-B 循环区间", L"مسح حلقة A-B", L"Сбросить цикл A-B", L"A-B-Schleife löschen", L"Limpar loop A-B", L"A-B-lus wissen", L"Wyczyść pętlę A-B", L"A-B döngüsünü temizle"));
	tip(m_btnBarPrev, LL14(L"1つ前の小節へ移動します（PageUp / [ キー）", L"Jump to previous bar (PageUp / [)", L"Mesure précédente (Page préc. / [)", L"Battuta precedente (Pag↑ / [)", L"Compás anterior (Re Pág / [)",
		L"이전 마디로 이동 (PageUp / [)", L"跳到上一小节 (PageUp / [)", L"المازورة السابقة", L"Предыдущий такт", L"Vorheriger Takt (Bild↑ / [)", L"Compasso anterior", L"Vorige maat", L"Poprzedni takt", L"Önceki ölçü"));
	tip(m_btnBarNext, LL14(L"1つ次の小節へ移動します（PageDown / ] キー）", L"Jump to next bar (PageDown / ])", L"Mesure suivante (Page suiv. / ])", L"Battuta successiva (Pag↓ / ])", L"Compás siguiente (Av Pág / ])",
		L"다음 마디로 이동 (PageDown / ])", L"跳到下一小节 (PageDown / ])", L"المازورة التالية", L"Следующий такт", L"Nächster Takt (Bild↓ / ])", L"Compasso seguinte", L"Volgende maat", L"Następny takt", L"Sonraki ölçü"));
	tip(m_btnBarGo, LL14(L"入力した小節番号へジャンプします（Ctrl+G でも移動可能）", L"Jump to entered bar number (Ctrl+G)", L"Aller à la mesure (Ctrl+G)", L"Vai alla battuta (Ctrl+G)", L"Ir al compás (Ctrl+G)",
		L"지정한 마디로 이동 (Ctrl+G)", L"跳转到指定小节 (Ctrl+G)", L"الانتقال إلى المازورة", L"Перейти к такту", L"Zum Takt springen (Strg+G)", L"Ir ao compasso", L"Ga naar maat", L"Idź do taktu", L"Ölçüye git"));
	tip(m_edBar, LL14(L"移動したい小節番号を入力して Enter キーでジャンプします", L"Type a bar number and press Enter to jump", L"Numéro de mesure + Entrée", L"Numero battuta + Invio", L"Número de compás + Intro",
		L"마디 번호 입력 후 Enter", L"输入小节号按 Enter 跳转", L"رقم المازورة", L"Номер такта + Enter", L"Taktnummer + Eingabe", L"Número do compasso", L"Maatnummer + Enter", L"Numer taktu + Enter", L"Ölçü numarası + Enter"));
	tip(m_btnMute, LL14(L"現在選択中のパートを一時的に消音（ミュート）します（Mキー）", L"Mute/unmute the current part (M)", L"Couper/activer la partie (M)", L"Muto la parte (M)", L"Silenciar parte (M)",
		L"현재 파트 음소거 (M)", L"静音当前声部 (M)", L"كتم الجزء (M)", L"Мьют партии (M)", L"Part stummschalten (M)", L"Mudo da parte (M)", L"Part dempen (M)", L"Wycisz partię (M)", L"Partiyi sessize al (M)"));
	tip(m_btnSolo, LL14(L"現在選択中のパートだけを単独再生（ソロ）します（Sキー）", L"Solo/unsolo the current part (S)", L"Solo de la partie (S)", L"Solo la parte (S)", L"Solo de la parte (S)",
		L"현재 파트만 독주 (S)", L"独奏当前声部 (S)", L"منفرد الجزء (S)", L"Соло партии (S)", L"Part solo (S)", L"Solo da parte (S)", L"Part solo (S)", L"Solo partii (S)", L"Parti solo (S)"));
	tip(m_btnMore, LL14(L"詳細パネル（MIDIキーボード入力・CCレーン・和音・FX等）を開閉します", L"Show or hide the detail panel (MIDI In, CC lanes, chords, FX, properties)", L"Afficher/masquer le panneau détails", L"Mostra/nascondi dettagli", L"Mostrar/ocultar detalles",
		L"상세 패널(MIDI In/CC/화음/FX) 열기/닫기", L"展开或收起详细面板（MIDI输入/CC/和弦/FX）", L"تبديل لوحة التفاصيل", L"Показать/скрыть панель подробностей", L"Detailleiste ein-/ausblenden", L"Mostrar/ocultar detalhes", L"Detailpaneel tonen/verbergen", L"Pokaż/ukryj panel szczegółów", L"Ayrıntı panelini aç/kapat"));
	tip(m_infoBar, LL14(L"現在の小節・拍子・テンポ・調・編集パート・選択音符数をリアルタイム表示します", L"Shows current bar, meter, BPM, key, part, and selection count", L"Barre d'informations de position", L"Barra informazioni posizione", L"Barra de estado de posición",
		L"현재 마디·박자·템포·조·파트·선택 정보", L"实时显示小节、拍号、速度、调号、声部与选中数", L"شريط المعلومات الحالية", L"Текущая позиция, темп, размер и партия", L"Aktuelle Position, Takt, BPM, Tonart, Part", L"Barra de posição atual", L"Huidige positie en status", L"Bieżąca pozycja i stan", L"Geçerli konum çubuğu"));
	tip(m_btnExport, LL14(L"この曲を WAV / MP3 / FLAC などの音声ファイルに書き出します", L"Render and export this song to an audio file (WAV/MP3/FLAC etc.)", L"Exporter en fichier audio", L"Esporta in file audio", L"Exportar a archivo de audio",
		L"WAV/MP3 등 오디오 파일로 내보내기", L"将乐曲导出为 WAV/MP3 等音频文件", L"تصدير كملف صوتي", L"Экспорт песни в аудиофайл", L"Song als Audiodatei exportieren", L"Exportar para arquivo de áudio", L"Exporteren als audiobestand", L"Eksportuj do pliku audio", L"Ses dosyası olarak dışa aktar"));
	tip(m_btnPencil, LL14(L"音符ツール — 五線譜をクリックして音符や休符を配置します（配置時に試聴発音）", L"Note tool — click on the staff to place notes/rests (auditions on click)", L"Outil note — placer des notes sur la portée", L"Strumento nota — posiziona note sul pentagramma", L"Herramienta nota — colocar notas en el pentagrama",
		L"음표 도구 — 보표를 클릭해 음표/쉼표 입력", L"音符工具 — 点击五线谱放置音符或休止符", L"أداة النغمات — انقر لوضع نغمات", L"Инструмент нот — клик по нотоносцу ставит ноты", L"Notenwerkzeug — Klick setzt Noten/Pausen", L"Ferramenta nota — clique para colocar notas", L"Nootgereedschap — klik om noten te plaatsen", L"Narzędzie nut — kliknij aby wstawić nuty", L"Nota aracı — porteye tıklayarak nota ekle"));
	tip(m_btnErase, LL14(L"消しゴムツール — クリックまたはドラッグで音符を削除します", L"Eraser tool — click or drag over notes to delete them", L"Gomme — clic/glisser pour supprimer", L"Gomma — clic/trascina per cancellare", L"Borrador — clic/arrastrar para borrar",
		L"지우개 — 클릭/드래그로 음표 삭제", L"橡皮工具 — 点击或拖动删除音符", L"ممحاة — انقر/اسحب للحذف", L"Ластик — клик/перетаскивание удаляет ноты", L"Radierer — Klick/Ziehen löscht Noten", L"Borracha — clique/arraste para apagar", L"Gum — klik/sleep om te wissen", L"Gumka — klik/przeciągnij aby usunąć", L"Silgi — tıkla/sürükle ile sil"));
	tip(m_btnSel, LL14(L"選択ツール — 音符の選択・移動・ドラッグ範囲選択ができます（Deleteで削除、Ctrl+C/Vでコピー貼付）", L"Select tool — click/drag to select or move notes (Delete removes, Ctrl+C/V copies)", L"Sélection — cliquer/glisser, Suppr, Ctrl+C/V", L"Selezione — clic/trascina, Canc, Ctrl+C/V", L"Seleccionar — clic/arrastrar, Supr, Ctrl+C/V",
		L"선택 도구 — 음표 선택·이동·범위 지정 (Delete 삭제)", L"选择工具 — 点击或框选/移动音符（Delete删除）", L"تحديد — نقر/سحب وتحريك النغمات", L"Выбор — выделение и перемещение нот", L"Auswahl — Noten markieren/verschieben (Entf löscht)", L"Selecionar — clicar/arrastar e mover notas", L"Selecteren — klik/sleep noten (Del wist)", L"Zaznaczanie — wybieraj/przesuwaj nuty", L"Seçim aracı — notaları seç/taşı"));
	tip(m_btnPal, LL14(L"音符パレット窓を開閉します（全音符〜32分音符・連符・記号を一覧選択）", L"Toggle floating Note Palette window (durations, tuplets, markings)", L"Afficher/masquer la palette de notes", L"Mostra/nascondi tavolozza note", L"Mostrar/ocultar paleta de notas",
		L"음표 팔레트 창 열기/닫기", L"打开或关闭音符调色板窗口", L"لوحة النغمات", L"Палитра нот и длительностей", L"Notenpalette ein-/ausblenden", L"Paleta de notas", L"Notenpalet tonen/verbergen", L"Paleta nut", L"Nota paleti"));
	tip(m_btnTempo, LL14(L"テンポ設定 — 赤いマーカー位置から次のテンポ変化まで曲の速さ（BPM）を変更します", L"Tempo tool — change BPM from the red marker to the next tempo change", L"Tempo — modifier le BPM au marqueur", L"Tempo — cambia BPM al marcatore", L"Tempo — cambiar BPM en el marcador",
		L"템포 — 마커 위치부터 BPM 변경", L"速度 — 从红标记起修改曲速 BPM", L"إيقاع — تغيير BPM", L"Темп — задать BPM от маркера", L"Tempo — BPM ab Markierung setzen", L"Tempo — alterar BPM no marcador", L"Tempo — BPM wijzigen", L"Tempo — zmień BPM od znacznika", L"Tempo — işaretten BPM ayarla"));
	tip(m_btnKey, LL14(L"画面ピアノ鍵盤を開きます（マウスやPCキーボードで音色を確認しながら弾けます）", L"Open on-screen piano keyboard to audition tones with mouse or PC keys", L"Ouvrir le clavier virtuel", L"Apri tastiera virtuale", L"Abrir teclado en pantalla",
		L"화면 건반 열기 (음색 확인 및 연주)", L"打开屏幕钢琴键盘（可点击试音）", L"فتح لوحة مفاتيح البيانو", L"Открыть экранную клавиатуру", L"Bildschirmtastatur öffnen", L"Abrir teclado na tela", L"Schermtoetsenbord openen", L"Otwórz klawiaturę ekranową", L"Ekran klavyesini aç"));
	tip(m_dvWhole, LL14(L"全音符（4拍分・ショートカット: 1）", L"Whole note (4 beats · key 1)", L"Ronde (1)", L"Semibreve (1)", L"Redonda (1)", L"온음표 (1)", L"全音符（1）", L"كاملة (1)", L"Целая (1)", L"Ganze Note (1)", L"Semibreve (1)", L"Hele noot (1)", L"Cała nuta (1)", L"Birlik nota (1)"));
	tip(m_dvHalf, LL14(L"2分音符（2拍分・ショートカット: 2）", L"Half note (2 beats · key 2)", L"Blanche (2)", L"Minima (2)", L"Blanca (2)", L"2분음표 (2)", L"二分音符（2）", L"بيضاء (2)", L"Половинная (2)", L"Halbe Note (2)", L"Mínima (2)", L"Halve noot (2)", L"Półnuta (2)", L"İkilik nota (2)"));
	tip(m_dvQuarter, LL14(L"4分音符（1拍分・ショートカット: 3）", L"Quarter note (1 beat · key 3)", L"Noire (3)", L"Semiminima (3)", L"Negra (3)", L"4분음표 (3)", L"四分音符（3）", L"سوداء (3)", L"Четвертная (3)", L"Viertelnote (3)", L"Semínima (3)", L"Kwartnoot (3)", L"Ćwierćnuta (3)", L"Dörtlük nota (3)"));
	tip(m_dv8, LL14(L"8分音符（半拍・ショートカット: 4）", L"8th note (half beat · key 4)", L"Croche (4)", L"Croma (4)", L"Corchea (4)", L"8분음표 (4)", L"八分音符（4）", L"ذات سن (4)", L"Восьмая (4)", L"Achtelnote (4)", L"Colcheia (4)", L"Achtste noot (4)", L"Ósemka (4)", L"Sekizlik nota (4)"));
	tip(m_dv16, LL14(L"16分音符（1/4拍・ショートカット: 5）", L"16th note (1/4 beat · key 5)", L"Double croche (5)", L"Semicroma (5)", L"Semicorchea (5)", L"16분음표 (5)", L"十六分音符（5）", L"ذات سنين (5)", L"Шестнадцатая (5)", L"Sechzehntelnote (5)", L"Semicolcheia (5)", L"Zestiende noot (5)", L"Szesnastka (5)", L"Onaltılık nota (5)"));
	tip(m_dv32, LL14(L"32分音符（1/8拍・ショートカット: 6）", L"32nd note (1/8 beat · key 6)", L"Triple croche (6)", L"Biscroma (6)", L"Fusa (6)", L"32분음표 (6)", L"三十二分音符（6）", L"ذات 3 أسنان (6)", L"Тридцать вторая (6)", L"Zweiunddreißigstel (6)", L"Fusa (6)", L"Tweeëndertigste (6)", L"Trzydziestka druga (6)", L"Otuzikilik nota (6)"));
	tip(m_dvDot, LL14(L"付点（長さを1.5倍にします・ショートカット: .）", L"Dotted note (1.5× duration · key .)", L"Note pointée (.)", L"Nota puntata (.)", L"Nota con puntillo (.)", L"점음표 (.)", L"附点（.）", L"منقطة (.)", L"С точкой (.)", L"Punktiert (.)", L"Pontuada (.)", L"Gepunteerd (.)", L"Z kropką (.)", L"Noktalı (.)"));
	tip(m_dvTriplet, LL14(L"三連符（3つで2個分の長さにします）", L"Triplet (3 notes in the time of 2)", L"Triolet", L"Terzina", L"Tresillo", L"셋잇단음표", L"三连音", L"ثلاثي", L"Триоль", L"Triole", L"Tercina", L"Triool", L"Triola", L"Üçleme"));
	tip(m_dvRest, LL14(L"休符モード切替 — ONで音符の代わりに休符を入力します（Rキー）", L"Rest mode — place rests instead of notes (R)", L"Mode silence (R)", L"Modalità pausa (R)", L"Modo silencio (R)", L"쉼표 입력 모드 (R)", L"休止符模式（R）", L"وضع السكتة (R)", L"Режим паузы (R)", L"Pausenmodus (R)", L"Modo pausa (R)", L"Rustmodus (R)", L"Tryb pauzy (R)", L"Sus modu (R)"));
	tip(m_dvTie, LL14(L"選択中の同じ高さの音符をタイでつなぎます（Ctrl+T）", L"Tie selected same-pitch notes together (Ctrl+T)", L"Lier les notes sélectionnées (Ctrl+T)", L"Lega note selezionate (Ctrl+T)", L"Ligar notas seleccionadas (Ctrl+T)", L"선택 음표를 타이로 연결 (Ctrl+T)", L"用连音线连接选中音符（Ctrl+T）", L"ربط النغمات (Ctrl+T)", L"Связать выбранные ноты лигой (Ctrl+T)", L"Noten mit Bindebogen verbinden (Strg+T)", L"Ligar notas (Ctrl+T)", L"Noten verbinden (Ctrl+T)", L"Połącz łukiem (Ctrl+T)", L"Notaları bağla (Ctrl+T)"));
	tip(m_accSharp, LL14(L"シャープ（♯）— 入力する音の高さを半音上げます", L"Sharp (#) — raise placed note by a semitone", L"Dièse (#)", L"Diesis (#)", L"Sostenido (#)", L"샵 (#) — 반음 올림", L"升号（♯）— 升高半音", L"دييز (#)", L"Диез (#)", L"Kreuz (#)", L"Sustenido (#)", L"Kruis (#)", L"Krzyżyk (#)", L"Diyez (#)"));
	tip(m_accNatural, LL14(L"ナチュラル（♮）— 調号の♯/♭を打ち消して元の音にします", L"Natural (♮) — cancel key signature accidental", L"Bécarre (♮)", L"Bequadro (♮)", L"Becuadro (♮)", L"내추럴 (♮) — 제자리표", L"还原号（♮）", L"بيكار (♮)", L"Бекар (♮)", L"Auflösungszeichen (♮)", L"Bequadro (♮)", L"Herstellingsteken (♮)", L"Kasownik (♮)", L"Natürel (♮)"));
	tip(m_accFlat, LL14(L"フラット（♭）— 入力する音の高さを半音下げます", L"Flat (♭) — lower placed note by a semitone", L"Bémol (♭)", L"Bemolle (♭)", L"Bemol (♭)", L"플랫 (♭) — 반음 내림", L"降号（♭）— 降低半音", L"بيمول (♭)", L"Бемоль (♭)", L"Be (♭)", L"Bemol (♭)", L"Mol (♭)", L"Bemol (♭)", L"Bemol (♭)"));
	tip(m_btnKeySig, LL14(L"曲の調号（ハ長調・イ短調・♯/♭の数）を設定します", L"Set key signature (C major, G major, etc.)", L"Définir l'armure", L"Imposta armatura di chiave", L"Fijar armadura", L"곡의 조표 설정", L"设置调号", L"دليل المقام", L"Задать тональность", L"Tonart / Vorzeichen setzen", L"Definir armadura", L"Toonsoort instellen", L"Ustaw tonację", L"Armatür ayarla"));
	tip(m_snap, LL14(L"入力スナップ — 音符を置くタイミングの最小単位（音価自動 / 16分 / 8分など）", L"Snap grid — timing resolution for placing and moving notes", L"Grille de magnétisme", L"Griglia di aggancio", L"Cuadrícula de ajuste", L"입력 스냅 격자 단위", L"输入吸附网格精度", L"شبكة المحاذاة", L"Сетка привязки", L"Einrast-Raster", L"Grade de encaixe", L"Uitlijnraster", L"Siatka przyciągania", L"Izgara yapışması"));
	tip(m_zoom, LL14(L"譜面の横幅ズーム（50%〜200%）を変更します", L"Horizontal zoom of the score (50%–200%)", L"Zoom horizontal de la partition", L"Zoom orizzontale", L"Zoom horizontal", L"악보 가로 확대/축소", L"乐谱横向缩放", L"تكبير أفقي", L"Горизонтальный масштаб", L"Horizontaler Zoom", L"Zoom horizontal", L"Horizontale zoom", L"Powiększenie poziome", L"Yatay yakınlaştırma"));
	tip(m_pasteMode, LL14(L"貼り付け方式: 上書き / 挿入（Ctrl+Shift+V は常に挿入）", L"Paste mode: Overwrite / Insert (Ctrl+Shift+V always inserts)", L"Coller: écraser / insérer", L"Incolla: sovrascrivi / inserisci", L"Pegar: sobrescribir / insertar",
		L"붙여넣기: 덮어쓰기/삽입", L"粘贴：覆盖/插入", L"لصق: استبدال/إدراج", L"Вставка: замена/вставка", L"Einfügen: überschreiben/einfügen", L"Colar: sobrescrever/inserir", L"Plakken: overschrijven/invoegen", L"Wklej: nadpisz/wstaw", L"Yapıştır: üzerine yaz/ekle"));
	tip(m_btnHelp, LL14(L"初心者向け操作ガイド・ショートカット一覧・コマンド説明を開きます", L"Open beginner score guide, shortcuts, and command reference", L"Ouvrir le guide et l'aide", L"Apri guida e comandi", L"Abrir guía y comandos",
		L"초보자 가이드·단축키·명령 설명", L"打开操作指南与命令说明", L"دليل الأوامر والدرجات", L"Справка по командам и партитуре", L"Bedienungsanleitung & Befehle", L"Ajuda de comandos / partitura", L"Handleiding & commando's", L"Pomoc i skróty", L"Yardım ve kısayollar"));
	tip(m_btnText, LL14(L"テキスト作曲ウィンドウ（MMLエディタ）を開きます", L"Open Text Composer window (MIDI/MICP MML editor)", L"Ouvrir le compositeur texte", L"Apri compositore testo", L"Abrir compositor de texto",
		L"텍스트 작곡 창(MML) 열기", L"打开文本作曲窗口（MML）", L"فتح مؤلف النص", L"Открыть текстовый композер", L"Textkomponist öffnen", L"Abrir compositor de texto", L"Tekstcomponist openen", L"Otwórz kompozytor tekstowy", L"Metin besteciyi aç"));
	tip(m_btnFx, LL14(L"インサートFX — 選択パートに VST エフェクト（リバーブ・EQ等）を挿します", L"Insert FX — attach VST effects to the current part (@VSTFX)", L"Insert FX — effets VST", L"Insert FX — effetti VST", L"Insert FX — efectos VST",
		L"인서트 FX — VST 이펙트 연결", L"插入FX — 添加 VST 效果器", L"إدراج FX — مؤثرات VST", L"Insert FX — VST-эффекты", L"Insert FX — VST-Effekte", L"Insert FX — efeitos VST", L"Insert FX — VST-effecten", L"Insert FX — efekty VST", L"Insert FX — VST efektleri"));
	tip(m_btnMark, LL14(L"マーカーツール — 上部ルーラーをクリックした位置に赤い再生開始ラインを置きます", L"Mark tool — click ruler to move the red playback start marker", L"Marqueur — clic règle", L"Marcatore — clic righello", L"Marcador — clic regla",
		L"마커 — 눈금자 클릭으로 재생 시작 위치 지정", L"标记 — 点击标尺设置红线播放起点", L"علامة — نقر المسطرة", L"Маркер — клик по линейке", L"Markierung — Klick auf Lineal", L"Marcador — clique na régua", L"Markering — klik op liniaal", L"Znacznik — klik na linijkę", L"İşaret — cetvele tıkla"));
	tip(m_btnShowAll, LL14(L"全32 MIDIチャンネルを五線譜にまとめて表示／戻す切替をします", L"Show all 32 MIDI channels on the staff", L"Afficher les 32 canaux MIDI", L"Mostra tutti i 32 canali MIDI", L"Mostrar los 32 canales MIDI",
		L"MIDI 32채널 모두 표시", L"显示全部32个MIDI通道", L"إظهار كل 32 قناة MIDI", L"Показать все 32 MIDI-канала", L"Alle 32 MIDI-Kanäle zeigen", L"Mostrar os 32 canais MIDI", L"Toon alle 32 MIDI-kanalen", L"Pokaż wszystkie 32 kanały MIDI", L"32 MIDI kanalını göster"));
	tip(m_ch, LL14(L"今編集している MIDI チャンネル（1〜32）を切り替えます（Tabキーでも移動）", L"Select active MIDI channel to edit (1–32 · Tab switches)", L"Canal MIDI cible (1–32)", L"Canale MIDI (1–32)", L"Canal MIDI (1–32)",
		L"편집 채널 선택 (MIDI 1–32)", L"切换当前编辑声部 (MIDI 1–32)", L"قناة التحرير (MIDI 1–32)", L"Канал правки (MIDI 1–32)", L"Zielkanal (MIDI 1–32)", L"Canal de edição (MIDI 1–32)", L"Bewerkkanaal (MIDI 1–32)", L"Kanał edycji (MIDI 1–32)", L"Düzenleme kanalı (MIDI 1–32)"));
	tip(m_stripKind0, LL14(L"CCレーン1の種類（強弱 Exp / 音量 Vol / ピッチ / ゲート / パン等）", L"CC lane 1 parameter: Exp / Vol / Pitch / Gate / Pan etc.", L"Paramètre piste CC 1", L"Parametro corsia CC 1", L"Parámetro pista CC 1",
		L"CC 레인 1 종류", L"CC车道1类型", L"نوع الممر 1", L"Параметр дорожки 1", L"CC-Spur 1 Typ", L"Tipo faixa CC 1", L"CC-baan 1 soort", L"Typ toru CC 1", L"CC şerit 1 türü"));
	tip(m_stripKind1, LL14(L"CCレーン2の種類（強弱 Exp / 音量 Vol / ピッチ / ゲート / パン等）", L"CC lane 2 parameter", L"Paramètre piste CC 2", L"Parametro corsia CC 2", L"Parámetro pista CC 2",
		L"CC 레인 2 종류", L"CC车道2类型", L"نوع الممر 2", L"Параметр дорожки 2", L"CC-Spur 2 Typ", L"Tipo faixa CC 2", L"CC-baan 2 soort", L"Typ toru CC 2", L"CC şerit 2 türü"));
	tip(m_stripKind2, LL14(L"CCレーン3の種類（強弱 Exp / 音量 Vol / ピッチ / ゲート / パン等）", L"CC lane 3 parameter", L"Paramètre piste CC 3", L"Parametro corsia CC 3", L"Parámetro pista CC 3",
		L"CC 레인 3 종류", L"CC车道3类型", L"نوع الممر 3", L"Параметр дорожки 3", L"CC-Spur 3 Typ", L"Tipo faixa CC 3", L"CC-baan 3 soort", L"Typ toru CC 3", L"CC şerit 3 türü"));
	tip(m_stripHgt0, LL14(L"CCレーン1の縦の高さ（小 / 中 / 大）", L"CC lane 1 height", L"Hauteur piste 1", L"Altezza corsia 1", L"Altura pista 1", L"레인1 높이", L"车道1高度", L"ارتفاع 1", L"Высота дорожки 1", L"Spur 1 Höhe", L"Altura 1", L"Hoogte 1", L"Wysokość 1", L"Şerit 1 yüksekliği"));
	tip(m_stripHgt1, LL14(L"CCレーン2の縦の高さ（小 / 中 / 大）", L"CC lane 2 height", L"Hauteur piste 2", L"Altezza corsia 2", L"Altura pista 2", L"레인2 높이", L"车道2高度", L"ارتفاع 2", L"Высота дорожки 2", L"Spur 2 Höhe", L"Altura 2", L"Hoogte 2", L"Wysokość 2", L"Şerit 2 yüksekliği"));
	tip(m_stripHgt2, LL14(L"CCレーン3の縦の高さ（小 / 中 / 大）", L"CC lane 3 height", L"Hauteur piste 3", L"Altezza corsia 3", L"Altura pista 3", L"레인3 높이", L"车道3高度", L"ارتفاع 3", L"Высота дорожки 3", L"Spur 3 Höhe", L"Altura 3", L"Hoogte 3", L"Wysokość 3", L"Şerit 3 yüksekliği"));
	tip(m_stripDraw, LL14(L"CCレーンの描き方（自由・直線・曲線・サイン波・水平・ランダム等）", L"CC lane draw shape: Free / Straight / Curve / Sine / Flat / Random / Step / Saw", L"Forme de tracé CC", L"Forma disegno CC", L"Forma de dibujo CC",
		L"CC 그리기 방식", L"CC绘制形状", L"رسم الشريط", L"Режим рисования CC", L"CC-Zeichenform", L"Forma desenho CC", L"CC-tekenvorm", L"Tryb rysowania CC", L"CC çizim şekli"));
	tip(m_stripLanes, LL14(L"五線譜の下に表示するCCレーンの数（なし / ×1 / ×2 / ×3）", L"Number of CC lanes shown below the staff (0–3)", L"Nombre de pistes CC (0–3)", L"Numero corsie CC (0–3)", L"Número de pistas CC (0–3)",
		L"CC 레인 개수 (없음/×1~3)", L"CC车道数量（无/×1~3）", L"عدد ممرات CC", L"Число CC-дорожек (0–3)", L"Anzahl CC-Spuren (0–3)", L"Número de faixas CC", L"Aantal CC-banen", L"Liczba torów CC", L"CC şerit sayısı"));
	tip(m_stripStep, LL14(L"CCレーンを描くときの横解像度（4分〜64分音符）", L"Horizontal grid resolution for CC lane drawing (1/4–1/64)", L"Résolution CC (1/4–1/64)", L"Risoluzione CC (1/4–1/64)", L"Resolución CC (1/4–1/64)",
		L"CC 가로 해상도 (1/4~1/64)", L"CC横向分辨率（1/4~1/64）", L"دقة CC", L"Разрешение CC (1/4–1/64)", L"CC-Auflösung (1/4–1/64)", L"Resolução CC", L"CC-resolutie", L"Rozdzielczość CC", L"CC çözünürlüğü"));
	tip(m_edNote, LL14(L"選択音符のMIDIノート番号（60 = 中央ド C4）", L"Selected note MIDI pitch number (60 = middle C4)", L"Numéro de note MIDI (60=C4)", L"Numero nota MIDI (60=C4)", L"Número de nota MIDI (60=C4)", L"MIDI 음높이 번호 (60=C4)", L"MIDI音高编号（60=C4）", L"رقم النغمة", L"Номер ноты MIDI (60=C4)", L"MIDI-Notennummer (60=C4)", L"Nota MIDI (60=C4)", L"MIDI-nootnummer (60=C4)", L"Numer nuty MIDI (60=C4)", L"MIDI nota no (60=C4)"));
	tip(m_edGt, LL14(L"選択音符のゲート（音の伸び %。小さいとスタッカート、100で一杯）", L"Selected note gate length % (smaller = staccato, 100 = full)", L"Gate % de la note", L"Gate % della nota", L"Gate % de la nota", L"게이트 길이 %", L"音符时值比例 %", L"طول البوابة %", L"Длина звучания %", L"Gate-Länge %", L"Gate %", L"Gate %", L"Gate %", L"Gate %"));
	tip(m_edVel, LL14(L"選択音符のベロシティ（音の強さ 1〜127）", L"Selected note velocity / loudness (1–127)", L"Vélocité (1–127)", L"Velocity (1–127)", L"Velocidad (1–127)", L"벨로시티(세기 1~127)", L"音符力度（1~127）", L"السرعة (1–127)", L"Велосити (1–127)", L"Anschlagstärke (1–127)", L"Velocidade (1–127)", L"Aanslagsterkte (1–127)", L"Siła uderzenia (1–127)", L"Hız/şiddet (1–127)"));
	tip(m_btnPropUpd, LL14(L"入力した音高・ゲート・強さを選択中の音符へ反映します", L"Apply Note / Gate / Vel values to selected note(s)", L"Appliquer aux notes sélectionnées", L"Applica alle note selezionate", L"Aplicar a notas seleccionadas", L"선택 음표에 속성 적용", L"应用到选中音符", L"تطبيق على المحدد", L"Применить к выбранным нотам", L"Auf markierte Noten anwenden", L"Aplicar às notas", L"Toepassen op selectie", L"Zastosuj do zaznaczonych", L"Seçili notalara uygula"));
	tip(m_qkVel, LL14(L"選択音符の強さ（ベロシティ 1〜127）。Enter または適用で反映", L"Quick edit velocity (1–127) for selected notes — press Enter or Apply", L"Vélocité rapide (1–127)", L"Velocity rapida (1–127)", L"Velocidad rápida (1–127)", L"빠른 세기(1~127) 편집", L"快速修改力度（1~127）", L"تعديل سريع للسرعة", L"Быстрая правка велосити", L"Schnell-Velocity (1–127)", L"Velocidade rápida", L"Snelle aanslag", L"Szybka głośność", L"Hızlı şiddet"));
	tip(m_qkGate, LL14(L"選択音符の長さ割合（ゲート %）。Enter または適用で反映", L"Quick edit gate % for selected notes — press Enter or Apply", L"Gate % rapide", L"Gate % rapido", L"Gate % rápido", L"빠른 게이트 % 편집", L"快速修改音长比例 %", L"تعديل سريع للبوابة", L"Быстрая правка Gate %", L"Schnell-Gate %", L"Gate % rápido", L"Snelle gate %", L"Szybki gate %", L"Hızlı gate %"));
	tip(m_qkPan, LL14(L"選択位置の左右定位（パン 0=左 / 64=中央 / 127=右）", L"Quick edit stereo pan (0=Left, 64=Center, 127=Right)", L"Pan rapide (0=G, 64=C, 127=D)", L"Pan rapido (0–127)", L"Pan rápido (0–127)", L"빠른 좌우 팬 (0~127)", L"快速修改声像（0左/64中/127右）", L"تعديل سريع للبان", L"Быстрая правка панорамы", L"Schnell-Pan (0–127)", L"Pan rápido", L"Snelle pan", L"Szybka panorama", L"Hızlı pan"));
	tip(m_qkVol, LL14(L"選択位置のパート音量（ボリューム 0〜127）", L"Quick edit channel volume (0–127)", L"Volume rapide (0–127)", L"Volume rapido (0–127)", L"Volumen rápido (0–127)", L"빠른 볼륨 (0~127)", L"快速修改音量（0~127）", L"تعديل سريع للصوت", L"Быстрая правка громкости", L"Schnell-Lautstärke (0–127)", L"Volume rápido", L"Snel volume", L"Szybka głośność", L"Hızlı ses"));
	tip(m_qkApply, LL14(L"クイック編集バーの数値を選択中の音符へまとめて反映します", L"Apply quick-bar values to all selected notes", L"Appliquer les valeurs rapides", L"Applica valori rapidi", L"Aplicar valores rápidos", L"빠른 편집 값을 선택 음표에 적용", L"将快速编辑值应用到选中音符", L"تطبيق القيم السريعة", L"Применить быстрые значения", L"Schnellwerte anwenden", L"Aplicar valores rápidos", L"Snelwaarden toepassen", L"Zastosuj szybkie wartości", L"Hızlı değerleri uygula"));
	tip(m_status, LL14(L"操作結果やヒントを表示します（Space=再生/停止 · 音符クリック試聴 · Delete=削除）", L"Status & tips (Space=play/stop · click to audition · Delete removes)", L"État et astuces", L"Stato e suggerimenti", L"Estado y consejos",
		L"상태 및 조작 힌트", L"状态与操作提示", L"الحالة والتلميحات", L"Состояние и подсказки", L"Status & Hinweise", L"Estado e dicas", L"Status & tips", L"Status i wskazówki", L"Durum ve ipuçları"));
	tip(m_midiInDev, LL14(L"外付け MIDI キーボード入力デバイスを選びます", L"External MIDI keyboard input device for score entry", L"Périphérique MIDI In", L"Dispositivo MIDI In", L"Dispositivo MIDI In",
		L"MIDI 건반 입력 장치 선택", L"选择外接 MIDI 键盘输入设备", L"جهاز MIDI In", L"Устройство MIDI In", L"MIDI-In-Gerät", L"Dispositivo MIDI In", L"MIDI-In-apparaat", L"Urządzenie MIDI In", L"MIDI In cihazı"));
	tip(m_midiInCh, LL14(L"MIDI キーボードから受け取るチャンネル（All / 1〜16）", L"MIDI In channel filter (All / 1–16)", L"Filtre canal MIDI In", L"Filtro canale MIDI In", L"Filtro canal MIDI In",
		L"MIDI In 채널 필터", L"MIDI In 通道过滤", L"مرشح قناة MIDI In", L"Фильтр канала MIDI In", L"MIDI-In-Kanalfilter", L"Filtro canal MIDI In", L"MIDI-In kanaalfilter", L"Filtr kanału MIDI In", L"MIDI In kanal filtresi"));
	tip(m_midiInMode, LL14(L"MIDI 入力モード: OFF / Step(1音ずつ入力) / Realtime(演奏録音)", L"MIDI input mode: OFF / Step entry / Realtime recording", L"Mode MIDI: OFF / Pas / Temps réel", L"Modalità MIDI: OFF / Step / Realtime", L"Modo MIDI: OFF / Paso / Tiempo real",
		L"MIDI 입력: OFF / 스텝 / 실시간", L"MIDI输入：关 / 步进 / 实时录音", L"وضع MIDI In", L"Режим MIDI: OFF / Шаг / Реалтайм", L"MIDI-Modus: AUS / Schritt / Echtzeit", L"Modo MIDI: OFF / Passo / Real", L"MIDI-modus: UIT / Stap / Realtime", L"Tryb MIDI: WYŁ / Krok / Realtime", L"MIDI modu: KAPALI / Adım / Canlı"));
	tip(m_follow, LL14(L"再生中の画面スクロール追従: OFF / 中央追従（滑らか） / ページ送り", L"Playback auto-scroll: OFF / Smooth center follow / Page turn", L"Suivi de lecture: OFF / Centre / Page", L"Segui riproduzione: OFF / Centro / Pagina", L"Seguir reproducción: OFF / Centro / Página",
		L"재생 중 자동 스크롤: OFF / 중앙 / 페이지", L"播放自动跟随：关 / 平滑居中 / 翻页", L"تتبع التشغيل التلقائي", L"Автопрокрутка: OFF / Центр / Страница", L"Auto-Scroll: AUS / Mitte / Seite", L"Auto-scroll: OFF / Centro / Página", L"Auto-scroll: UIT / Midden / Pagina", L"Auto-przewijanie: WYŁ / Środek / Strona", L"Otomatik kaydır: KAPALI / Orta / Sayfa"));
	tip(m_btnArr, LL14(L"アレンジメニュー — 自動伴奏や、ヒューマナイズ・グルーヴ等の表情付けを適用します", L"Arrange menu — auto accompaniment and expression presets (Humanize, Groove, etc.)", L"Menu Arrange — accompagnement auto et humanisation", L"Menu Arrange — accompagnamento auto e umanizzazione", L"Menú Arrange — acompañamiento auto y humanización",
		L"어레인지 메뉴 — 자동 반주 및 휴머나이즈/그루브", L"编曲菜单 — 自动伴奏及人性化/律动等表情预设", L"قائمة الترتيب والمرافقة التلقائية", L"Меню аранжировки — автоаккомпанемент и гуманизация", L"Arrange-Menü — Auto-Begleitung & Humanize", L"Menu Arranjo — acompanhamento e humanização", L"Arrange-menu — begeleiding en humanize", L"Menu aranżacji — akompaniament i humanizacja", L"Arrange menüsü — otomatik eşlik ve humanize"));
	tip(m_btnLayout, LL14(L"譜表パレット — 拍子（4/4・3/4等）・調号・移調を設定します", L"Layout palette — set meter, key signature, and transpose", L"Palette portée — mesure, armure, transposition", L"Tavolozza impaginazione — misura, tonalità", L"Paleta diseño — compás, armadura, transposición",
		L"보표 팔레트 — 박자·조표·이조 설정", L"谱表设置 — 拍号、调号与移调", L"تخطيط — إيقاع ونقل", L"Партитура — размер, тональность, транспонирование", L"Notation — Takt, Tonart, Transponieren", L"Layout — compasso, armadura", L"Layout — maat, toonsoort", L"Układ — metrum, tonacja", L"Düzen — ölçü, armatür, transpoz"));
	tip(m_btnChord, LL14(L"和音入力メニュー — 選んだ和音タイプで1クリック和音入力やコード記号配置ができます", L"Chord menu — sticky chord placement, expand selection to chords, or enter chord symbol", L"Menu accords — saisie d'accords", L"Menu accordi — inserimento accordi", L"Menú acordes — entrada de acordes",
		L"화음 입력 메뉴 — 원클릭 화음 입력/코드 기호", L"和弦菜单 — 单击输入和弦或按记号生成", L"قائمة الأوتار", L"Меню аккордов — ввод аккордов", L"Akkord-Menü — Akkordeingabe", L"Menu acordes", L"Akkoordmenu", L"Menu akordów", L"Akor menüsü"));
	tip(m_btnPatt, LL14(L"リズムパターンメニュー — 選んだリズム型を1クリックで自動配置します", L"Pattern menu — click on the staff to stamp rhythm patterns", L"Menu motifs rythmiques", L"Menu pattern ritmici", L"Menú patrones rítmicos",
		L"리듬 패턴 메뉴 — 클릭으로 리듬형 배치", L"节奏型菜单 — 单击自动铺设节奏型", L"قائمة الأنماط الإيقاعية", L"Меню ритм-паттернов", L"Rhythmusmuster-Menü", L"Menu padrões rítmicos", L"Ritme-patronen", L"Menu wzorców rytmicznych", L"Ritim deseni menüsü"));
	tip(m_btnRoll, LL14(L"ピアノロールを開きます（音の長さや高さを棒グラフで直感的に編集）", L"Open Piano Roll editor (edit note lengths and pitches visually)", L"Ouvrir le Piano Roll", L"Apri Piano Roll", L"Abrir Piano Roll",
		L"피아노 롤 창 열기", L"打开钢琴卷帘编辑器", L"فتح رول البيانو", L"Открыть Пианоролл", L"Klavierrolle öffnen", L"Abrir Piano Roll", L"Piano-roll openen", L"Otwórz Piano Roll", L"Piyano rulosunu aç"));
	CCustomControlUtility::FinalizeDialogToolTip(m_tooltip, 460, 15000);
}

void CSasamiMidiScoreDlg::LayoutChrome()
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
	auto vis = [&](CWnd& w, int show) {
		if (!w.GetSafeHwnd()) return;
		w.ShowWindow(show ? SW_SHOW : SW_HIDE);
	};
	auto place = [&](CWnd& w, int minW) {
		if (!w.GetSafeHwnd() || !(w.GetStyle() & WS_VISIBLE)) return;
		const int ww = ScChromeButtonWidth(&w, minW, 168);
		if (x > pad && x + ww > right) { y += btnH + 4; x = pad; }
		w.MoveWindow(x, y, ww, btnH);
		x += ww + 4;
	};
	auto groupGap = [&]() { x += 10; };
	const int detail = m_chromeDetail ? 1 : 0;

	/* 1行目: ファイル ｜ 再生・ループ・追従 ｜ アレンジ・ビュー・書き出し ｜ 詳細・ヘルプ */
	vis(m_btnOpen, 1); vis(m_btnSave, 1); vis(m_btnNew, 1);
	vis(m_btnPlay, 1); vis(m_btnRangePlay, 1); vis(m_btnExport, 1);
	vis(m_btnMark, 1); vis(m_btnLoopA, 1); vis(m_btnLoopB, 1); vis(m_btnLoopClr, 1);
	vis(m_follow, 1); vis(m_btnArr, 1); vis(m_btnShowAll, 1);
	vis(m_btnText, 1); vis(m_btnRoll, 1); vis(m_btnHelp, 1); vis(m_btnMore, 1);
	place(m_btnOpen, 56); place(m_btnSave, 56); place(m_btnNew, 56);
	groupGap();
	place(m_btnPlay, 84); place(m_btnRangePlay, 76);
	groupGap();
	place(m_btnMark, 48); place(m_btnLoopA, 26); place(m_btnLoopB, 26); place(m_btnLoopClr, 48);
	if (m_follow.GetSafeHwnd()) {
		if (x > pad && x + 92 > right) { y += btnH + 4; x = pad; }
		m_follow.MoveWindow(x, y, 92, btnH); x += 98;
	}
	groupGap();
	place(m_btnArr, 68);
	place(m_btnRoll, 88);
	place(m_btnText, 64);
	place(m_btnShowAll, 50);
	place(m_btnExport, 68);
	groupGap();
	place(m_btnMore, 60);
	place(m_btnHelp, 52);
	y += btnH + 6;
	x = pad;

	/* 2行目: 音源（全32ch） ｜ 入力ツール（標準DAW順: 選択→音符→消去） ｜ 音価 ｜ 臨時記号・スナップ・ズーム ｜ パート ｜ 小節ナビ */
	if (m_outLbl.GetSafeHwnd()) {
		if (x > pad && x + 64 > right) { y += btnH + 4; x = pad; }
		m_outLbl.MoveWindow(x, y + 4, 60, 20);
		x += 64;
	}
	if (m_out.GetSafeHwnd()) {
		if (x > pad && x + 168 > right) { y += btnH + 4; x = pad; }
		layoutCombo(m_out, x, y, 168, btnH + 4, 200);
		x += 174;
		groupGap();
	}
	if (m_gsMapLbl.GetSafeHwnd()) {
		if (x > pad && x + 52 > right) { y += btnH + 4; x = pad; }
		m_gsMapLbl.MoveWindow(x, y + 4, 48, 20);
		x += 52;
	}
	if (m_gsMap.GetSafeHwnd()) {
		if (x > pad && x + 148 > right) { y += btnH + 4; x = pad; }
		layoutCombo(m_gsMap, x, y, 148, btnH + 4, 180);
		x += 154;
		groupGap();
	}
	vis(m_btnSel, 1); vis(m_btnPencil, 1); vis(m_btnErase, 1);
	vis(m_btnPal, 1); vis(m_btnTempo, 1); vis(m_btnKey, 1);
	place(m_btnSel, 56); place(m_btnPencil, 56); place(m_btnErase, 64);
	place(m_btnPal, 56); place(m_btnTempo, 56); place(m_btnKey, 56);
	groupGap();
	place(m_dvWhole, 26); place(m_dvHalf, 26); place(m_dvQuarter, 26);
	place(m_dv8, 26); place(m_dv16, 30); place(m_dv32, 30);
	place(m_dvDot, 22); place(m_dvTriplet, 22); place(m_dvRest, 30); place(m_dvTie, 26);
	groupGap();
	place(m_accSharp, 22); place(m_accNatural, 22); place(m_accFlat, 22);
	place(m_btnKeySig, 48);
	if (m_snap.GetSafeHwnd()) {
		if (x > pad && x + 96 > right) { y += btnH + 4; x = pad; }
		layoutCombo(m_snap, x, y, 96, btnH + 4, 120); x += 102;
	}
	if (m_zoom.GetSafeHwnd()) {
		if (x > pad && x + 72 > right) { y += btnH + 4; x = pad; }
		layoutCombo(m_zoom, x, y, 72, btnH + 4, 100); x += 78;
	}
	groupGap();
	if (m_ch.GetSafeHwnd()) { layoutCombo(m_ch, x, y, 118, btnH + 4, 160); x += 124; }
	place(m_btnMute, 56); place(m_btnSolo, 48);
	groupGap();
	place(m_btnBarPrev, 26);
	if (m_edBar.GetSafeHwnd()) {
		if (x > pad && x + 44 > right) { y += btnH + 4; x = pad; }
		m_edBar.MoveWindow(x, y + 2, 40, 22); x += 44;
	}
	place(m_btnBarNext, 26);
	place(m_btnBarGo, 56);
	y += btnH + 6;

	/* 3行目: 位置情報 HUD（小節/拍子/BPM/調/パート/選択） */
	if (m_infoBar.GetSafeHwnd()) {
		m_infoBar.MoveWindow(pad, y, max(200, rc.Width() - pad * 2), 20);
		m_infoBar.ShowWindow(SW_SHOW);
	}
	y += 24;

	/* 詳細パネル（MIDI In / プロパティ / 編曲補助 / CC）。既定は閉じて譜面を広く。 */
	vis(m_edNote, detail); vis(m_edGt, detail); vis(m_edVel, detail); vis(m_btnPropUpd, detail);
	vis(m_midiInDev, detail); vis(m_midiInCh, detail); vis(m_midiInMode, detail);
	vis(m_btnLayout, detail); vis(m_btnChord, detail); vis(m_btnPatt, detail); vis(m_btnFx, detail);
	vis(m_pasteMode, detail);
	vis(m_stripLanes, detail); vis(m_stripStep, detail); vis(m_stripDraw, detail);
	if (detail) {
		x = pad;
		const int propY = y;
		const int labW = 44;
		const int edW = 52;
		auto field = [&](CWnd& ed) {
			if (!ed.GetSafeHwnd()) return;
			ed.MoveWindow(x + labW, propY, edW, 22);
			x += labW + edW + 8;
		};
		field(m_edNote);
		field(m_edGt);
		field(m_edVel);
		place(m_btnPropUpd, 52);
		groupGap();
		layoutCombo(m_midiInDev, x, y, 150, cbH); x += 156;
		layoutCombo(m_midiInCh, x, y, 64, cbH); x += 70;
		layoutCombo(m_midiInMode, x, y, 100, cbH); x += 106;
		place(m_btnLayout, 52);
		place(m_btnChord, 52);
		place(m_btnPatt, 72);
		place(m_btnFx, 80);
		layoutCombo(m_pasteMode, x, y, 88, cbH, 120);
		y += cbH + 6;
		x = pad;
		layoutCombo(m_stripLanes, x, y, 110, cbH, 140); x += 116;
		layoutCombo(m_stripStep, x, y, 80, cbH, 120); x += 86;
		layoutCombo(m_stripDraw, x, y, 120, cbH, 168);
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
			vis(m_stripKind0, 1); vis(m_stripHgt0, 1);
			vis(m_stripKind1, m_ui.stripCount >= 2); vis(m_stripHgt1, m_ui.stripCount >= 2);
			vis(m_stripKind2, m_ui.stripCount >= 3); vis(m_stripHgt2, m_ui.stripCount >= 3);
			y += cbH + 6;
		} else {
			vis(m_stripKind0, 0); vis(m_stripHgt0, 0);
			vis(m_stripKind1, 0); vis(m_stripHgt1, 0);
			vis(m_stripKind2, 0); vis(m_stripHgt2, 0);
		}
	} else {
		vis(m_stripKind0, 0); vis(m_stripHgt0, 0);
		vis(m_stripKind1, 0); vis(m_stripHgt1, 0);
		vis(m_stripKind2, 0); vis(m_stripHgt2, 0);
	}
	if (m_status.GetSafeHwnd())
		m_status.MoveWindow(pad, y, max(200, rc.Width() - pad * 2), 20);
	y += 22;
	const int helpH = 48;
	const int qkH = m_qkShown ? 28 : 0;
	const int rollH = m_ui.showRollSplit ? 140 : 0;
	const int bodyBotLimit = rc.Height() - pad - helpH - rollH - qkH;
	const int chromeBottom = y;
	m_bodyRc.SetRect(pad, chromeBottom, max(pad + 40, rc.Width()), max(chromeBottom + 40, bodyBotLimit));
	/* H-scroll track reserved at bottom of body; strip sits above it (not crushed). */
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
	{
		const int qkTop = rc.Height() - pad - helpH - qkH;
		auto placeQk = [&](CWnd& w, int x, int wid, int show) {
			if (!w.GetSafeHwnd()) return;
			if (!show) { w.ShowWindow(SW_HIDE); return; }
			w.MoveWindow(x, qkTop + 3, wid, 22);
			w.ShowWindow(SW_SHOW);
		};
		int qx = pad;
		placeQk(m_qkLbl, qx, 88, m_qkShown); qx += 92;
		placeQk(m_qkVelL, qx, 44, m_qkShown); qx += 46;
		placeQk(m_qkVel, qx, 44, m_qkShown); qx += 50;
		placeQk(m_qkGateL, qx, 48, m_qkShown); qx += 50;
		placeQk(m_qkGate, qx, 44, m_qkShown); qx += 50;
		placeQk(m_qkPanL, qx, 44, m_qkShown); qx += 46;
		placeQk(m_qkPan, qx, 44, m_qkShown); qx += 50;
		placeQk(m_qkVolL, qx, 44, m_qkShown); qx += 46;
		placeQk(m_qkVol, qx, 44, m_qkShown); qx += 50;
		placeQk(m_qkApply, qx, 56, m_qkShown);
	}
	if (m_helpBar.GetSafeHwnd())
		m_helpBar.MoveWindow(pad, rc.Height() - pad - helpH, max(200, rc.Width() - pad * 2), helpH);
	UpdateScrollBars();
	m_bInLayout = FALSE;
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
	if (m_rollRc.Width() > 0)
		InvalidateRect(m_rollRc, FALSE);
	ScStaffRepaintChrome(this, m_bodyRc.top);
	UpdateHelpBar();
}

void CSasamiMidiScoreDlg::UpdateScrollBars()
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

void CSasamiMidiScoreDlg::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogExBase::OnSize(nType, cx, cy);
	if (!m_bInLayout && m_btnOpen.GetSafeHwnd() && cx > 0 && cy > 0)
		LayoutChrome();
}

void CSasamiMidiScoreDlg::OnActivate(UINT nState, CWnd* pWndOther, BOOL bMinimized)
{
	CCustomBlurDialogExBase::OnActivate(nState, pWndOther, bMinimized);
	if (nState != WA_INACTIVE && !bMinimized)
		CSasamiNotePaletteDlg::BindComposerNotify(this);
}

BOOL CSasamiMidiScoreDlg::OnEraseBkgnd(CDC* pDC)
{
	if (!pDC) return TRUE;
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	const int saved = pDC->SaveDC();
	ScStaffExcludeChildWindows(*pDC, this);
	/* Chrome above staff body only — body is double-buffered in OnPaint. */
	CRect chrome(0, cap, rc.right, (m_bodyRc.top > cap) ? m_bodyRc.top : rc.bottom);
	if (chrome.Height() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), chrome, RGB(236, 237, 242), 255);
#else
		pDC->FillSolidRect(&chrome, RGB(236, 237, 242));
#endif
	}
	CRect below(0, m_bodyRc.bottom, rc.right, rc.bottom);
	if (below.Height() > 0) {
#if CCUSTOM_AERO_SUPPORT
		CCC_FillRectAlpha(pDC->GetSafeHdc(), below, RGB(236, 237, 242), 255);
#else
		pDC->FillSolidRect(&below, RGB(236, 237, 242));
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
		CCC_FillRectAlpha(pDC->GetSafeHdc(), side, RGB(236, 237, 242), 255);
#else
		pDC->FillSolidRect(&side, RGB(236, 237, 242));
#endif
	}
	pDC->RestoreDC(saved);
	return TRUE;
}

void CSasamiMidiScoreDlg::UpdateHelpBar()
{
	if (m_helpBar.GetSafeHwnd()) {
		wchar_t buf[512];
		ScStaffFormatHelpBar(buf, 512, &m_ui, 0, m_curCh);
		ScStaffSetWndTextIfChanged(&m_helpBar, buf);
	}
	UpdateInfoBar();
}

void CSasamiMidiScoreDlg::UpdateInfoBar()
{
	if (!m_infoBar.GetSafeHwnd()) return;
	const int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	const uint32_t tk = m_ui.previewActive ? m_ui.playheadTick : m_ui.markerTick;
	int bar = 1, beat = 1, rem = 0;
	ScStaffBarBeatFromTick(m_doc.ev, m_doc.evCount, tk, mn, md, &bar, &beat, &rem);
	int curN = mn, curD = md;
	ScStaffMeterAtTick(m_doc.ev, m_doc.evCount, tk, mn, md, &curN, &curD);
	int bpm = ScStaffBpmFromTempoT(m_doc.tempoT);
	{
		const int col = ScStaffStripTickToCol(&m_ui, tk);
		if (col >= 0 && col < SC_STRIP_COLS_MAX && m_ui.globalTempoStrip[col] >= 40)
			bpm = (int)m_ui.globalTempoStrip[col];
	}
	const int ks = ScStaffKeySigAtTick(m_doc.ev, m_doc.evCount, tk, m_ui.keySig);
	const int drum = ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, m_curCh, 0);
	const int slot = ScMidiPartDrumSlot(m_doc.ev, m_doc.evCount, m_curCh, 0);
	const wchar_t* partKind = drum
		? (slot ? LL14(L"ドラム2", L"Drum2", L"Batt.2", L"Batt.2", L"Bat.2", L"드럼2", L"鼓2", L"طبول2", L"Бар.2", L"Drum2", L"Bat.2", L"Drum2", L"Per.2", L"Davul2")
			: LL14(L"ドラム1", L"Drum1", L"Batt.1", L"Batt.1", L"Bat.1", L"드럼1", L"鼓1", L"طبول1", L"Бар.1", L"Drum1", L"Bat.1", L"Drum1", L"Per.1", L"Davul1"))
		: LL14(L"通常", L"Melodic", L"Mélod.", L"Melod.", L"Melód.", L"일반", L"普通", L"عادي", L"Обычн.", L"Melod.", L"Melód.", L"Melod.", L"Melod.", L"Melodik");
	wchar_t dur[96];
	ScStaffFormatDurationStatus(dur, 96, &m_ui);
	CString s;
	s.Format(LL14(
		L"小節 %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  選択 %d  |  %s  %s",
		L"Bar %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Sel %d  |  %s  %s",
		L"Mes. %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Sél. %d  |  %s  %s",
		L"Batt. %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Sel. %d  |  %s  %s",
		L"Comp. %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Sel. %d  |  %s  %s",
		L"마디 %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  선택 %d  |  %s  %s",
		L"小节 %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  选中 %d  |  %s  %s",
		L"ماز. %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  تحديد %d  |  %s  %s",
		L"Такт %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Выд. %d  |  %s  %s",
		L"Takt %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Ausw. %d  |  %s  %s",
		L"Comp. %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Sel. %d  |  %s  %s",
		L"Maat %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Sel. %d  |  %s  %s",
		L"Takt %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Zazn. %d  |  %s  %s",
		L"Ölçü %d.%d  |  %d/%d  |  BPM %d  |  %s  |  MIDI %d %s  |  Seç. %d  |  %s  %s"),
		bar, beat, curN, curD, bpm, ScStaffKeySigName(ks),
		m_curCh + 1, partKind, m_ui.nSel, ScStaffToolName(m_ui.tool), dur);
	ScStaffSetWndTextIfChanged(&m_infoBar, s);
	if (m_edBar.GetSafeHwnd() && GetFocus() != &m_edBar) {
		CString b; b.Format(L"%d", bar);
		ScStaffSetWndTextIfChanged(&m_edBar, b);
	}
}

static int StripComboKind(const CComboBox& cb)
{
	const int i = cb.GetCurSel();
	if (i < 0) return -1;
	return (int)cb.GetItemData(i);
}

void CSasamiMidiScoreDlg::SyncStripCombos()
{
	const int part1 = m_curCh + 1;
	auto fillKind = [&](CCustomComboBox& cb, int sel) {
		cb.ResetContent();
		const int n = ScStaffStripKindComboCount(part1);
		int pick = 0;
		for (int i = 0; i < n; i++) {
			wchar_t name[96];
			const int kind = ScStaffStripKindComboItem(part1, i, name, 96);
			const int idx = cb.AddString(name);
			if (idx >= 0) cb.SetItemData(idx, (DWORD_PTR)kind);
			if (kind == sel) pick = idx >= 0 ? idx : 0;
		}
		cb.SetCurSel(pick);
		cb.SetDroppedWidth(280);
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

void CSasamiMidiScoreDlg::OnCbnStrip()
{
	int k0 = StripComboKind(m_stripKind0);
	int k1 = StripComboKind(m_stripKind1);
	int k2 = StripComboKind(m_stripKind2);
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

void CSasamiMidiScoreDlg::RefreshStrip()
{
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
	ScStaffEnsureStripFromDoc(&m_ui, m_doc.ev, m_doc.evCount, m_curCh);
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
}

static void ScAuditionSelection(const ScEvent* ev, int n, const ScStaffUi* u);

static int QkChanAt(const ScEvent* ev, int n, int ch, uint32_t tick, uint8_t kind, int deflt)
{
	int v = deflt;
	if (!ev) return v;
	for (int i = 0; i < n; i++) {
		if ((int)ev[i].ch != ch || ev[i].kind != kind) continue;
		if (ev[i].tick > tick) continue;
		v = (int)ev[i].a;
	}
	return v;
}

static void QkUpsertChan(ScEvent* ev, int* n, int ch, uint32_t tick, uint8_t kind, int value)
{
	if (!ev || !n || ch < 0 || ch >= SC_MIDI_CH) return;
	if (value < 0) value = 0;
	if (value > 127) value = 127;
	for (int i = 0; i < *n; i++) {
		if ((int)ev[i].ch == ch && ev[i].kind == kind && ev[i].tick == tick) {
			ev[i].a = (uint8_t)value;
			return;
		}
	}
	if (*n >= SC_EV_MAX) return;
	ScEvent& e = ev[(*n)++];
	e = ScEvent{};
	e.tick = tick;
	e.seq = (uint32_t)(*n);
	e.ch = (uint8_t)ch;
	e.kind = kind;
	e.a = (uint8_t)value;
}

void CSasamiMidiScoreDlg::SyncQuickBar()
{
	if (!m_qkVel.GetSafeHwnd()) return;
	int nNote = 0;
	int vel = -1, gate = -1, pan = -1, vol = -1;
	int velMix = 0, gateMix = 0, panMix = 0, volMix = 0;
	const int nSel = m_ui.nSel;
	for (int s = 0; s < nSel; s++) {
		const int ix = m_ui.selList[s];
		if (ix < 0 || ix >= m_doc.evCount) continue;
		const ScEvent& e = m_doc.ev[ix];
		if (e.kind != SC_EV_NOTE && e.kind != SC_EV_TIE) continue;
		const int ev = (int)e.b;
		const int eg = (e.c >= 1 && e.c <= 100) ? (int)e.c : 100;
		const int ep = QkChanAt(m_doc.ev, m_doc.evCount, (int)e.ch, e.tick, SC_EV_PAN, 64);
		const int eo = QkChanAt(m_doc.ev, m_doc.evCount, (int)e.ch, e.tick, SC_EV_VOL, 100);
		if (nNote == 0) { vel = ev; gate = eg; pan = ep; vol = eo; }
		else {
			if (vel != ev) velMix = 1;
			if (gate != eg) gateMix = 1;
			if (pan != ep) panMix = 1;
			if (vol != eo) volMix = 1;
		}
		nNote++;
	}
	const int show = nNote > 0 ? 1 : 0;
	if (show != m_qkShown) {
		m_qkShown = show;
		if (!m_bInLayout)
			LayoutChrome();
	}
	if (!show) {
		m_qkVelDirty = m_qkGateDirty = m_qkPanDirty = m_qkVolDirty = 0;
		return;
	}
	CString cap;
	cap.Format(LL14(L"選択 %d音", L"Sel %d", L"Sél %d", L"Sel %d", L"Sel %d",
		L"선택 %d", L"选择 %d", L"%d", L"Выбр %d", L"Wahl %d", L"Sel %d", L"Sel %d", L"Zazn %d", L"Seç %d"), nNote);
	if (m_qkLbl.GetSafeHwnd()) m_qkLbl.SetWindowText(cap);
	m_qkFill = 1;
	auto put = [&](CCustomEdit& ed, int* dirty, int val, int mix) {
		if (GetFocus() == &ed) return;
		CString s;
		if (!mix && val >= 0) s.Format(L"%d", val);
		ed.SetWindowText(s);
		*dirty = 0;
	};
	put(m_qkVel, &m_qkVelDirty, vel, velMix);
	put(m_qkGate, &m_qkGateDirty, gate, gateMix);
	put(m_qkPan, &m_qkPanDirty, pan, panMix);
	put(m_qkVol, &m_qkVolDirty, vol, volMix);
	m_qkFill = 0;
}

void CSasamiMidiScoreDlg::OnQkEditChange(UINT id)
{
	if (m_qkFill) return;
	if (id == IDC_SAE_QK_VEL) m_qkVelDirty = 1;
	else if (id == IDC_SAE_QK_GATE) m_qkGateDirty = 1;
	else if (id == IDC_SAE_QK_PAN) m_qkPanDirty = 1;
	else if (id == IDC_SAE_QK_VOL) m_qkVolDirty = 1;
}

void CSasamiMidiScoreDlg::OnQkApply()
{
	ApplyQuickBar();
}

void CSasamiMidiScoreDlg::ApplyQuickBar()
{
	if (!m_qkVelDirty && !m_qkGateDirty && !m_qkPanDirty && !m_qkVolDirty) return;
	auto read = [](CCustomEdit& ed, int lo, int hi, int* out) -> int {
		if (!ed.GetSafeHwnd()) return 0;
		CString t; ed.GetWindowText(t); t.Trim();
		if (t.IsEmpty()) return 0;
		int v = _wtoi(t);
		if (v < lo) v = lo;
		if (v > hi) v = hi;
		*out = v;
		return 1;
	};
	int vel = 100, gate = 100, pan = 64, vol = 100;
	const int doVel = m_qkVelDirty && read(m_qkVel, 1, 127, &vel);
	const int doGate = m_qkGateDirty && read(m_qkGate, 1, 100, &gate);
	const int doPan = m_qkPanDirty && read(m_qkPan, 0, 127, &pan);
	const int doVol = m_qkVolDirty && read(m_qkVol, 0, 127, &vol);
	if (!doVel && !doGate && !doPan && !doVol) return;
	HistPush();
	uint8_t seen[SC_MIDI_CH];
	uint32_t tick0[SC_MIDI_CH];
	memset(seen, 0, sizeof(seen));
	int nTouch = 0;
	for (int s = 0; s < m_ui.nSel; s++) {
		const int ix = m_ui.selList[s];
		if (ix < 0 || ix >= m_doc.evCount) continue;
		ScEvent& e = m_doc.ev[ix];
		if (e.kind != SC_EV_NOTE && e.kind != SC_EV_TIE) continue;
		if (doVel) e.b = (uint8_t)vel;
		if (doGate) e.c = (uint8_t)gate;
		const int ch = (int)e.ch;
		if (ch < 0 || ch >= SC_MIDI_CH) continue;
		if (!seen[ch] || e.tick < tick0[ch]) tick0[ch] = e.tick;
		seen[ch] = 1;
		nTouch++;
	}
	if (!nTouch) return;
	for (int ch = 0; ch < SC_MIDI_CH; ch++) {
		if (!seen[ch]) continue;
		if (doPan) {
			QkUpsertChan(m_doc.ev, &m_doc.evCount, ch, tick0[ch], SC_EV_PAN, pan);
			VstLiveMidiToPart(ch + 1, (DWORD)(0xB0 | (ch & 15)) | (10u << 8) | ((DWORD)pan << 16));
		}
		if (doVol) {
			QkUpsertChan(m_doc.ev, &m_doc.evCount, ch, tick0[ch], SC_EV_VOL, vol);
			VstLiveMidiToPart(ch + 1, (DWORD)(0xB0 | (ch & 15)) | (7u << 8) | ((DWORD)vol << 16));
		}
	}
	m_qkVelDirty = m_qkGateDirty = m_qkPanDirty = m_qkVolDirty = 0;
	PushDocToText();
	InvalidateRect(m_bodyRc, FALSE);
	if (doVel) ScAuditionSelection(m_doc.ev, m_doc.evCount, &m_ui);
	m_status.SetWindowText(LL14(
		L"選択ノートへ反映しました",
		L"Applied to the selected notes",
		L"Appliqué aux notes",
		L"Applicato alle note",
		L"Aplicado a las notas",
		L"선택 음표에 적용",
		L"已应用到选中音符",
		L"طُبّق على النغمات",
		L"Применено к нотам",
		L"Auf die Noten angewendet",
		L"Aplicado às notas",
		L"Toegepast op de noten",
		L"Zastosowano do nut",
		L"Seçili notalara uygulandı"));
}

void CSasamiMidiScoreDlg::SyncPropFromSel()
{
	SyncQuickBar();
	m_propMode = 0;
	if (m_ui.selEv < 0 || m_ui.selEv >= m_doc.evCount) {
		m_edNote.SetWindowText(L"");
		m_edGt.SetWindowText(L"");
		m_edVel.SetWindowText(L"");
		return;
	}
	const ScEvent& e = m_doc.ev[m_ui.selEv];
	if (e.kind != SC_EV_NOTE) return;
	CString s;
	s.Format(L"%d", (int)e.a);
	m_edNote.SetWindowText(s);
	int gate = (e.c >= 1 && e.c <= 100) ? (int)e.c : 100;
	s.Format(L"%d", gate);
	m_edGt.SetWindowText(s);
	s.Format(L"%d", (int)e.b);
	m_edVel.SetWindowText(s);
}

void CSasamiMidiScoreDlg::OpenNotePropsForSel()
{
	if (m_ui.selEv < 0 || m_ui.selEv >= m_doc.evCount) return;
	ScEvent& e = m_doc.ev[m_ui.selEv];
	if (e.kind != SC_EV_NOTE) return;
	SyncPropFromSel();
	/* MICP [midiCh:dataArea]: VST slot follows midiCh (trackPart), not dataArea. */
	int part = (int)e.ch + 1;
	if (e.ch < SC_MIDI_CH && m_doc.trackPart[e.ch] != 0xFF)
		part = (int)m_doc.trackPart[e.ch] + 1;
	if (part < 1) part = 1;
	if (part > 32) part = 32;
	SyncVstBindsFromLive();
	CSasamiNotePropsDlg::OpenForEvent(this, &e, 0, part);
}

void CSasamiMidiScoreDlg::OnPaint()
{
	CPaintDC dc(this);
	CRect rc;
	GetClientRect(&rc);
	ScStaffCaptionPaintThenExclude(dc, m_hWnd);
	ScStaffExcludeChildWindows(dc, this);

	/* Chrome labels — never blit staff bitmap over toolbar buttons. */
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(RGB(40, 40, 55));
	CFont* oldLab = dc.SelectObject(GetFont());
	if (m_propMode == 1) {
		auto lab = [&](CWnd& ed, const wchar_t* text) {
			if (!ed.GetSafeHwnd()) return;
			CRect er; ed.GetWindowRect(&er); ScreenToClient(&er);
			CRect lr(er.left - 42, er.top, er.left - 4, er.bottom);
			dc.DrawText(text, lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		};
		lab(m_edNote, L"Prog");
		lab(m_edGt, L"MSB");
		lab(m_edVel, L"LSB");
	} else {
		auto lab = [&](CWnd& ed, const wchar_t* text) {
			if (!ed.GetSafeHwnd()) return;
			CRect er; ed.GetWindowRect(&er); ScreenToClient(&er);
			CRect lr(er.left - 42, er.top, er.left - 4, er.bottom);
			dc.DrawText(text, lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		};
		lab(m_edNote, LL14(L"音", L"Note", L"Note", L"Nota", L"Nota", L"음", L"音", L"نغمة", L"Нота", L"Note", L"Nota", L"Noot", L"Nuta", L"Nota"));
		lab(m_edGt, LL14(L"長さ", L"Gate", L"Durée", L"Durata", L"Duración", L"길이", L"长度", L"مدة", L"Длина", L"Länge", L"Duração", L"Duur", L"Długość", L"Süre"));
		lab(m_edVel, LL14(L"強さ", L"Vel", L"Vel", L"Vel", L"Vel", L"세기", L"力度", L"قوة", L"Сила", L"Stärke", L"Vel", L"Sterkte", L"Siła", L"Güç"));
	}
	dc.SelectObject(oldLab);

	CRect body = m_bodyRc;
	if (body.Width() < 8 || body.Height() < 8) return;
	const uint64_t bodyKey = ScStaffViewKey(&m_ui, m_doc.ev, m_doc.evCount,
		body.Width(), body.Height(), m_curCh, 0);
	HDC bodyMem = NULL;
	const int bodyHit = ScViewCacheBegin(this, 0, dc.GetSafeHdc(), body.Width(), body.Height(), bodyKey, &bodyMem);
	if (!bodyMem) return;
	if (!bodyHit) {
	CDC mem;
	mem.Attach(bodyMem);
	m_ui.paintOmitPlayhead = 1;
	mem.FillSolidRect(0, 0, body.Width(), body.Height(), RGB(236, 237, 242));
	CRect track = m_trackRc; track.OffsetRect(-body.left, -body.top);
	CRect grid = m_gridRc; grid.OffsetRect(-body.left, -body.top);
	CRect strip = m_stripRc; strip.OffsetRect(-body.left, -body.top);
	if (track.Width() > 2 && track.Height() > 2)
		ScStaffPaintTracks(mem, track, &m_ui, m_curCh, m_doc.ev, m_doc.evCount);
	if (grid.Width() > 2 && grid.Height() > 2)
		ScStaffPaintStaves(mem, grid, &m_ui, m_doc.ev, m_doc.evCount, 0, m_curCh, m_doc.tempoT);
	if (strip.Width() > 2 && strip.Height() > 2)
		ScStaffPaintStrip(mem, strip, &m_ui);
	if (m_ui.marqueeOn) {
		m_ui.marqueeX0 -= body.left; m_ui.marqueeX1 -= body.left;
		m_ui.marqueeY0 -= body.top; m_ui.marqueeY1 -= body.top;
		ScStaffPaintMarquee(mem, &m_ui);
		m_ui.marqueeX0 += body.left; m_ui.marqueeX1 += body.left;
		m_ui.marqueeY0 += body.top; m_ui.marqueeY1 += body.top;
	}
	CRect bodyRel(0, 0, body.Width(), body.Height());
	CRect viewRel(0, 0, m_gridRc.Width(), m_trackRc.bottom - m_bodyRc.top);
	/* Clear scroll gutter before thumbs — staff must not bleed into +/- / scrollbar. */
	const int sbGutter = ScStaffScrollGutterW();
	if (sbGutter > 0 && body.Width() > sbGutter)
		mem.FillSolidRect(body.Width() - sbGutter, 0, sbGutter, body.Height(), RGB(236, 237, 242));
	ScStaffPaintScrollThumbs(mem, bodyRel, bodyRel, viewRel, &m_ui, max(1, m_gridRc.Width()), max(1, m_gridRc.Height()),
		m_doc.ev, m_doc.evCount);
	mem.Detach();
	m_ui.paintOmitPlayhead = 0;
	ScViewCacheCommit(this, 0, bodyKey);
	}
	ScViewCacheBlit(this, 0, dc.GetSafeHdc(), body.left, body.top, body.Width(), body.Height());
	ScStaffPaintTransportBar(dc, m_gridRc, &m_ui, m_doc.ev, m_doc.evCount);
	if (m_ui.showRollSplit && m_rollRc.Width() > 8)
		ScPianoRollPaint(dc, m_rollRc, &m_rollView, m_doc.ev, m_doc.evCount, &m_ui, m_curCh);
}

void CSasamiMidiScoreDlg::UpdateNoteCursor()
{
	if (m_blankCur) {
		::DestroyCursor(m_blankCur);
		m_blankCur = NULL;
	}
	if (m_ui.tool == SC_TOOL_PENCIL || m_ui.tool == SC_TOOL_TEMPO)
		m_blankCur = ScStaffCreateBlankCursor();
}

void CSasamiMidiScoreDlg::UpdateHover(CPoint pt)
{
	m_ui.hoverValid = 0;
	if (!m_gridRc.PtInRect(pt)) return;
	/* ruler / tempo band / Prog strip: no ghost note */
	if (pt.y < ScStaffGridBodyTop(m_gridRc.top, &m_ui)) return;
	if (ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, pt, NULL)) return;
	if (ScStaffHitPartBand(m_gridRc, &m_ui, pt, NULL, NULL, NULL, NULL)) return;
	if (m_ui.tool != SC_TOOL_PENCIL && m_ui.tool != SC_TOOL_TEMPO) return;
	int hitTr = -1;
	int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, pt, &hitTr);
	/* Same recovery as PlaceOrEditAt — HitNote==-1 on gauge edge still allows staff hover. */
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
	if (m_ui.tool == SC_TOOL_PENCIL) {
		m_ui.placeRest = m_placeRest;
		const int written = ScStaffYToMidiNoteTrack(&m_ui, hitTr, staffTop, pt.y, m_ui.hoverTick, m_doc.ev, m_doc.evCount) + m_accidental;
		const int oct = ScStaffOttavaOctaves(m_doc.ev, m_doc.evCount, hitTr, m_ui.hoverTick);
		m_ui.hoverNote = ScStaffWrittenToSounding(written, oct);
	}
	m_ui.hoverTrack = hitTr;
	m_ui.hoverX = pt.x;
	m_ui.hoverY = pt.y;
	m_ui.hoverValid = 1;
}

void CSasamiMidiScoreDlg::UpdateHoverStatus(CPoint pt)
{
	wchar_t st[256];
	if (!ScStaffFormatPointerStatus(&m_ui, m_doc.ev, m_doc.evCount, 0, m_gridRc, pt, st, 256))
		return;
	if (wcscmp(st, m_lastHoverSt) == 0) return;
	wcsncpy_s(m_lastHoverSt, st, _TRUNCATE);
	if (m_status.GetSafeHwnd())
		m_status.SetWindowText(st);
}

static void ScAuditionSelection(const ScEvent* ev, int n, const ScStaffUi* u)
{
	if (!ev || !u || n <= 0) return;
	int parts[12], notes[12], vels[12], c = 0;
	auto take = [&](int ix) {
		if (c >= 12 || ix < 0 || ix >= n) return;
		const ScEvent& e = ev[ix];
		if (e.kind != SC_EV_NOTE && e.kind != SC_EV_TIE) return;
		const int part = (int)e.ch + 1;
		const int note = ScStaffEvWrittenMidi(ev, n, e, 0, (int)e.ch) & 127;
		for (int i = 0; i < c; i++) {
			if (parts[i] == part && notes[i] == note) return;
		}
		parts[c] = part;
		notes[c] = note;
		int vel = e.b ? (int)e.b : 100;
		if (vel < 1) vel = 100;
		vels[c] = vel;
		c++;
	};
	if (u->nSel > 0) {
		for (int i = 0; i < u->nSel; i++) take(u->selList[i]);
	} else if (u->selEv >= 0) {
		take(u->selEv);
	}
	if (c > 0) VstLiveAuditionHits(parts, notes, vels, c, 280);
}

void CSasamiMidiScoreDlg::PlaceOrEditAt(CPoint pt)
{
	int snapTr = -1;
	if (ScStaffSnapMarkerToToneExcClick(m_gridRc, m_trackRc, &m_ui, m_doc.ev, m_doc.evCount, pt, &snapTr)) {
		m_curCh = snapTr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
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
	/* Prog/Bank strip on score: select chip, never place notes */
	int ctrlTr = -1;
	int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, pt, &ctrlTr);
	int markTr = -1;
	int mark = ScStaffHitStaffMark(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, pt, &markTr);
	int hitTr = -1;
	int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, pt, &hitTr);

	if (m_ui.tool == SC_TOOL_ERASER) {
		int del = -1;
		if (ctrl >= 0) del = ctrl;
		else if (mark >= 0) del = mark;
		else if (hit >= 0) del = hit;
		if (del >= 0) {
			ScStaffSelSetPrimary(&m_ui, del);
			ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui);
			RefreshStrip();
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"削除しました", L"Deleted", L"Supprimé", L"Eliminato", L"Eliminado", L"삭제됨", L"已删除", L"تم الحذف", L"Удалено", L"Gelöscht", L"Apagado", L"Verwijderd", L"Usunięto", L"Silindi"));
		} else if (m_ui.stripCount > 0 && m_stripRc.PtInRect(pt)) {
			int lane = 0, col = 0, val = 0;
			if (ScStaffHitStrip(m_stripRc, &m_ui, pt, &lane, &col, &val)) {
				m_ui.strip[lane][col] = (m_ui.stripKind[lane] == SC_STRIP_PITCH) ? 64 : 0;
				ScStaffApplyStripToDocMidi(&m_doc, m_curCh, &m_ui);
				InvalidateRect(m_stripRc, FALSE);
			}
		} else {
			m_ui.eraseDrag = 1;
			SetCapture();
		}
		return;
	}

	if (ctrl >= 0) {
		m_ui.selEv = ctrl;
		m_curCh = m_doc.ev[ctrl].ch;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		if (ScStaffIsStaffMarkKind(m_doc.ev[ctrl].kind, 0)) {
			ScStaffSelSetPrimary(&m_ui, ctrl);
			m_status.SetWindowText(LL14(L"マーク選択 — Delete/Backspace/消しゴムで |: :| Ped. 8va… を削除", L"Mark selected — Delete/Backspace / Eraser removes |: :| Ped. 8va…", L"Marque sélectionnée — Suppr/Gomme enlève |: :| Ped. 8va…", L"Segno selezionato — Canc/Gomma rimuove |: :| Ped. 8va…", L"Marca seleccionada — Supr/Borrar quita |: :| Ped. 8va…", L"마크 선택 — Delete/Backspace/지우개로 |: :| Ped. 8va… 삭제", L"已选标记 — Delete/Backspace/橡皮删除 |: :| Ped. 8va…", L"علامة محددة — Delete/Backspace/الممحاة تزيل |: :| Ped. 8va…", L"Знак выбран — Delete/Backspace/ластик удаляет |: :| Ped. 8va…", L"Zeichen gewählt — Entf/Radierer entfernt |: :| Ped. 8va…", L"Marca selecionada — Del/borracha remove |: :| Ped. 8va…", L"Markering geselecteerd — Del/gum verwijdert |: :| Ped. 8va…", L"Zaznaczono znak — Del/gumka usuwa |: :| Ped. 8va…", L"İşaret seçili — Del/silgi |: :| Ped. 8va… siler"));
			InvalidateRect(m_bodyRc, FALSE);
			return;
		}
		if (m_doc.ev[ctrl].kind == SC_EV_PROG || m_doc.ev[ctrl].kind == SC_EV_BANK) {
			/* Score Prog/Bank chip → tone/VST assign at this chip's tick (multi VST2). */
			m_ui.markerTick = m_doc.ev[ctrl].tick;
			int part = m_curCh + 1;
			if (m_curCh >= 0 && m_curCh < 32 && m_doc.trackPart[m_curCh] != 0xFF)
				part = (int)m_doc.trackPart[m_curCh] + 1;
			OpenVstForPart(part);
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
			ScAuditionSelection(m_doc.ev, m_doc.evCount, &m_ui);
			m_status.SetWindowText(LL14(L"選択中 — Delete/Backspace で削除。Exp/Vol/Pitch はこの MIDI ch のみ。", L"Selected — Delete/Backspace removes. Exp/Vol/Pitch apply to this MIDI ch only.", L"Sélection — Suppr. Exp/Vol/Pitch = ce canal MIDI seulement.", L"Selezione — Canc. Exp/Vol/Pitch solo su questo ch MIDI.", L"Selección — Supr. Exp/Vol/Pitch solo en este ch MIDI.", L"선택됨 — Delete/Backspace 삭제. Exp/Vol/Pitch는 이 MIDI ch만.", L"已选 — Delete/Backspace 删除。Exp/Vol/Pitch 仅本 MIDI 通道。", L"محدد — Delete/Backspace. Exp/Vol/Pitch لهذه قناة MIDI فقط.", L"Выбрано — Delete/Backspace. Exp/Vol/Pitch только для этого MIDI ch.", L"Auswahl — Entf. Exp/Vol/Pitch nur für diesen MIDI-Kanal.", L"Selecionado — Del. Exp/Vol/Pitch só neste ch MIDI.", L"Geselecteerd — Del. Exp/Vol/Pitch alleen dit MIDI-kanaal.", L"Zaznaczono — Del. Exp/Vol/Pitch tylko ten kanał MIDI.", L"Seçili — Del. Exp/Vol/Pitch yalnızca bu MIDI ch."));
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
	if (m_ui.tool == SC_TOOL_TEMPO) {
		if (hit == -2 && hitTr >= 0) {
			const int quant = ScStaffPlaceQuant(&m_ui);
			uint32_t tick = ScStaffXToTick(pt.x, m_ui.scrollX, ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount), m_ui.pxBeat, quant, &m_ui, m_doc.ev, m_doc.evCount);
			if (m_doc.evCount < SC_EV_MAX) {
				ScEvent& te = m_doc.ev[m_doc.evCount++];
				te.tick = tick;
				te.ch = 0;
				te.kind = SC_EV_TEMPO;
				te.a = (uint8_t)(m_doc.tempoT & 0xFF);
				te.b = (uint8_t)((m_doc.tempoT >> 8) & 0xFF);
				te.c = 0;
				te.dur = 0;
				RefreshStrip();
				InvalidateRect(m_bodyRc, FALSE);
			}
		}
		return;
	}
	/* pencil */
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
		ScAuditionSelection(m_doc.ev, m_doc.evCount, &m_ui);
		m_status.SetWindowText(LL14(L"音符選択 — Delete/Backspace で削除。Exp/Pitch はチャンネル単位。", L"Note selected — Delete/Backspace to remove. Exp/Pitch are per-channel.", L"Note sélectionnée — Suppr. Exp/Pitch par canal.", L"Nota selezionata — Canc. Exp/Pitch per canale.", L"Nota seleccionada — Supr. Exp/Pitch por canal.", L"음표 선택 — Delete/Backspace 삭제. Exp/Pitch는 채널별.", L"已选音符 — Delete/Backspace 删除。Exp/Pitch 按通道。", L"نغمة محددة — Delete/Backspace. Exp/Pitch لكل قناة.", L"Нота выбрана — Delete/Backspace. Exp/Pitch по каналам.", L"Note gewählt — Entf. Exp/Pitch pro Kanal.", L"Nota selecionada — Del. Exp/Pitch por canal.", L"Noot geselecteerd — Del. Exp/Pitch per kanaal.", L"Zaznaczono nutę — Del. Exp/Pitch per kanał.", L"Nota seçili — Del. Exp/Pitch kanal bazlı."));
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	/* Empty staff: HitNote returns -2. Also recover if hit==-1 but Y is in a staff lane. */
	if (hit != -2 || hitTr < 0) {
		if (!m_gridRc.PtInRect(pt) || pt.y < m_gridRc.top + SC_RULER_H) return;
		int yCursor = m_gridRc.top + SC_RULER_H - m_ui.scrollY;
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
		if (note < 0) note = 0;
		if (note > 127) note = 127;
		m_ui.dragMode = 0;
		HistPush();
		if (m_placeRest) {
			ScMidiAddRest(&m_doc, tick, hitTr, m_ui.placeDur);
			if (m_doc.evCount > 0)
				m_ui.selEv = m_doc.evCount - 1;
		} else if (m_ui.patternMode) {
			int vel = 100;
			CString vs; m_edVel.GetWindowText(vs);
			if (!vs.IsEmpty()) vel = _wtoi(vs);
			if (vel < 1) vel = 1;
			if (vel > 127) vel = 127;
			ScPatternPlace(m_doc.ev, &m_doc.evCount, SC_EV_MAX, hitTr,
				tick, note, vel, 100, m_ui.patternId, 1,
				m_ui.meterNumer, m_ui.meterDenom, SC_PPQN);
			m_ui.markerTick = tick + (uint32_t)ScPatternSpanTicks(m_ui.patternId, 1,
				m_ui.meterNumer, m_ui.meterDenom, SC_PPQN);
			m_ui.selEv = m_doc.evCount > 0 ? m_doc.evCount - 1 : -1;
			m_status.SetWindowText(ScPatternName(m_ui.patternId));
		} else if (m_ui.chordMode) {
			int vel = 100;
			CString vs; m_edVel.GetWindowText(vs);
			if (!vs.IsEmpty()) vel = _wtoi(vs);
			if (vel < 1) vel = 1;
			if (vel > 127) vel = 127;
			const int n0 = m_doc.evCount;
			ScChordPlaceAt(m_doc.ev, &m_doc.evCount, SC_EV_MAX, hitTr,
				tick, note, m_ui.placeDur, vel, 100, m_ui.chordType, m_ui.chordVoices,
				SC_EV_NOTE, 0);
			if (m_accidental > 0 && m_doc.evCount > n0)
				m_doc.ev[n0].flags = (uint8_t)((m_doc.ev[n0].flags & ~SC_EF_ACC_MASK) | SC_EF_ACC_SHARP);
			else if (m_accidental < 0 && m_doc.evCount > n0)
				m_doc.ev[n0].flags = (uint8_t)((m_doc.ev[n0].flags & ~SC_EF_ACC_MASK) | SC_EF_ACC_FLAT);
			m_ui.selEv = m_doc.evCount > 0 ? m_doc.evCount - 1 : -1;
			m_ui.dragEv = -1;
			SyncPropFromSel();
			{
				int pitches[8];
				int nv = ScChordBuildPitches(note, m_ui.chordType, m_ui.chordVoices, pitches, 8);
				int durMs = (int)(ScStaffSecFromTick((uint32_t)m_ui.placeDur, m_doc.tempoT) * 1000.0);
				if (durMs < 80) durMs = 80;
				if (durMs > 1200) durMs = 1200;
				for (int i = 0; i < nv; i++)
					VstLiveAuditionNote(hitTr + 1, pitches[i], vel, durMs);
			}
			m_status.SetWindowText(ScChordTypeName(m_ui.chordType));
		} else {
			int vel = 100;
			CString vs; m_edVel.GetWindowText(vs);
			if (!vs.IsEmpty()) vel = _wtoi(vs);
			if (vel < 1) vel = 1;
			if (vel > 127) vel = 127;
			if (ScMidiAddNote(&m_doc, tick, hitTr, note, m_ui.placeDur, vel)) {
				m_doc.ev[m_doc.evCount - 1].c = 100;
				if (m_accidental > 0) m_doc.ev[m_doc.evCount - 1].flags |= SC_EF_ACC_SHARP;
				else if (m_accidental < 0) m_doc.ev[m_doc.evCount - 1].flags |= SC_EF_ACC_FLAT;
				m_ui.selEv = m_doc.evCount - 1;
				m_ui.dragEv = -1; /* don't drag-steal pitch on same click */
				SyncPropFromSel();
				/* DAW-like: sound on place (live VST audition). */
				{
					int durMs = (int)(ScStaffSecFromTick((uint32_t)m_ui.placeDur, m_doc.tempoT) * 1000.0);
					if (durMs < 80) durMs = 80;
					if (durMs > 1200) durMs = 1200;
					VstLiveAuditionNote(hitTr + 1, note, vel, durMs);
				}
				CString st;
				if (oct != 0)
					st.Format(L"N=%d (O%d) %s written=%d tick=%u",
						note, note / 12, ScStaffOttavaLabel(oct), written, (unsigned)tick);
				else
					st.Format(L"N=%d (O%d%s) tick=%u dur=%d",
						note, note / 12,
						(note % 12 == 0) ? L"C" : (note % 12 == 2) ? L"D" : (note % 12 == 4) ? L"E" :
						(note % 12 == 5) ? L"F" : (note % 12 == 7) ? L"G" : (note % 12 == 9) ? L"A" :
						(note % 12 == 11) ? L"B" : L"?",
						(unsigned)tick, m_ui.placeDur);
				m_status.SetWindowText(st);
			}
		}
		RefreshStrip();
		InvalidateRect(m_bodyRc, FALSE);
		PushDocToText();
	}
}


void CSasamiMidiScoreDlg::RefreshProgLabels()
{
	for (int i = 0; i < m_ui.trackCount && i < 32; i++) {
		if (!m_doc.bind.vstPath[i][0])
			ScMidiSetVstLabel(&m_ui, i, NULL);
		else
			ScMidiSetVstLabel(&m_ui, i, m_doc.bind.vstPath[i]);
		m_ui.progLabel[i][0] = 0;
	}
	for (int i = 0; i < m_doc.evCount; i++) {
		const ScEvent& e = m_doc.ev[i];
		const int ch = e.ch;
		if (ch < 0 || ch >= 32) continue;
		if (e.tick != 0) continue;
		if (e.kind == SC_EV_PROG) {
			/* Score PROG at tick 0 is canonical bind default for this channel. */
			m_doc.bind.vstProg[ch] = (int)e.a;
		} else if (e.kind == SC_EV_BANK) {
			m_doc.bind.vstBankMsb[ch] = (int)e.a;
			m_doc.bind.vstBankLsb[ch] = (int)e.b;
		}
	}
	for (int i = 0; i < m_ui.trackCount && i < 32; i++) {
		wchar_t name[48];
		name[0] = 0;
		const int prog = m_doc.bind.vstProg[i];
		const int msb = m_doc.bind.vstBankMsb[i] >= 0 ? m_doc.bind.vstBankMsb[i] : 0;
		const int lsb = m_doc.bind.vstBankLsb[i] >= 0 ? m_doc.bind.vstBankLsb[i] : 0;
		const int pc = prog >= 0 ? (prog & 127) : 0;

		/* Never VstLiveProgramName/Current here — Host32 PROGRAMS IPC freezes
		   the UI on tone-map return (and after preview). GS/XG table + tip only. */
		if (m_ui.vstLabel[i][0] && prog < 0)
			wcsncpy_s(name, m_ui.vstLabel[i], _TRUNCATE);
		int fromMap = 0;
		if (!name[0]) {
			const int isDrum = ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, i, 0);
			SasamiToneLookupVariation(msb, lsb, pc, isDrum, name, 48);
			fromMap = name[0] ? 1 : 0;
		}
		if (fromMap)
			_snwprintf_s(m_ui.progLabel[i], _TRUNCATE, L"%d %s", (pc & 127) + 1, name);
		else if (name[0])
			_snwprintf_s(m_ui.progLabel[i], _TRUNCATE, L"%s", name);
		else if (prog >= 0)
			_snwprintf_s(m_ui.progLabel[i], _TRUNCATE, L"Prog  %d", prog);
		else
			wcscpy_s(m_ui.progLabel[i], L"Prog  —");
		/* VST3 state chunks live in binds — not as Bank chips on the staff. */
		if (m_doc.bind.vstCompLen[i] > 0) {
			wchar_t withSt[80];
			_snwprintf_s(withSt, _TRUNCATE, L"%s  [%uk]",
				m_ui.progLabel[i],
				(unsigned)((m_doc.bind.vstCompLen[i] + 1023) / 1024));
			wcsncpy_s(m_ui.progLabel[i], withSt, _TRUNCATE);
		}
	}
}

/* Tone-map OK → tick-0 BANK/PROG from bind only (no edit boxes, no live IPC). */
void CSasamiMidiScoreDlg::ApplyBindProgToScore(int ch0, uint32_t atTick)
{
	if (ch0 < 0 || ch0 >= 32) return;
	int prog = m_doc.bind.vstProg[ch0];
	if (prog < 0) prog = 0;
	if (prog > 127) prog = 127;
	int msb = m_doc.bind.vstBankMsb[ch0];
	if (msb < 0) msb = 0;
	if (msb > 127) msb = 127;
	int lsb = m_doc.bind.vstBankLsb[ch0];
	if (lsb < 0) lsb = 0;
	if (lsb > 127) lsb = 127;
	m_doc.bind.vstProg[ch0] = prog;
	m_doc.bind.vstBankMsb[ch0] = msb;
	m_doc.bind.vstBankLsb[ch0] = lsb;

	uint32_t tick = atTick;
	const int askedMid = (atTick != 0) ? 1 : 0;
	if (!ScMidiPartAllowMidScoreTone(&m_doc.bind, ch0))
		tick = 0;

	if (!ScMidiApplyProgBankAt(&m_doc, ch0, tick, prog, msb, lsb))
		return;

	wchar_t name[48];
	name[0] = 0;
	SasamiToneLookupVariation(msb, lsb, prog,
		ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, ch0, tick) ? 1 : 0, name, 48);
	if (name[0])
		_snwprintf_s(m_ui.progLabel[ch0], _TRUNCATE, L"%d %s", (prog & 127) + 1, name);
	else
		_snwprintf_s(m_ui.progLabel[ch0], _TRUNCATE, L"Prog  %d", prog);

	InvalidateRect(m_trackRc, FALSE);
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
	int bar = 1, beat = 1, rem = 0;
	const int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	ScStaffBarBeatFromTick(m_doc.ev, m_doc.evCount, tick, mn, md, &bar, &beat, &rem);
	CString st;
	if (tick == 0 && askedMid)
		st.Format(LL14(
			L"MIDI %d  この音源は先頭の音色だけです（Prog %d / Bank %d/%d）",
			L"MIDI %d  this instrument keeps one tone at the start (Prog %d / Bank %d/%d)",
			L"MIDI %d  cet instrument ne garde qu’un timbre au début (Prog %d / Bank %d/%d)",
			L"MIDI %d  questo strumento ha un solo timbro all’inizio (Prog %d / Bank %d/%d)",
			L"MIDI %d  este instrumento solo tiene timbre al inicio (Prog %d / Bank %d/%d)",
			L"MIDI %d  이 음원은 맨 앞 음색만 가집니다 (Prog %d / Bank %d/%d)",
			L"MIDI %d  此音源只保留开头音色（Prog %d / Bank %d/%d）",
			L"MIDI %d  هذه الآلة تحتفظ بطابع البداية فقط (Prog %d / Bank %d/%d)",
			L"MIDI %d  у этого инструмента только начальный тембр (Prog %d / Bank %d/%d)",
			L"MIDI %d  dieses Instrument behält nur den Anfangsklang (Prog %d / Bank %d/%d)",
			L"MIDI %d  este instrumento só tem o timbre do início (Prog %d / Bank %d/%d)",
			L"MIDI %d  dit instrument houdt alleen de beginklank (Prog %d / Bank %d/%d)",
			L"MIDI %d  ten instrument ma tylko barwę na początku (Prog %d / Bank %d/%d)",
			L"MIDI %d  bu çalgı yalnız başlangıç tınısını tutar (Prog %d / Bank %d/%d)"),
			ch0 + 1, prog, msb, lsb);
	else if (tick == 0)
		st.Format(LL14(
			L"MIDI %d  音色 %d（PC#%d）Bank %d/%d を先頭に置きました。途中は赤バーを動かして左の音色行か、右クリックの「音色設定」",
			L"MIDI %d  tone %d (PC#%d) Bank %d/%d at the start. To change later, move the red bar and click the Tone row, or right-click Tone settings",
			L"MIDI %d  timbre %d (PC#%d) Bank %d/%d au début. Plus loin : barre rouge puis ligne Timbre, ou clic droit Réglage du timbre",
			L"MIDI %d  timbro %d (PC#%d) Bank %d/%d all’inizio. Più avanti: barra rossa e riga Timbro, o clic destro Impostazioni timbro",
			L"MIDI %d  timbre %d (PC#%d) Bank %d/%d al inicio. Más adelante: barra roja y fila Timbre, o clic derecho Ajustes de timbre",
			L"MIDI %d  음색 %d(PC#%d) Bank %d/%d 을 맨 앞에 두었습니다. 중간은 빨간 막대를 옮긴 뒤 왼쪽 음색 행, 또는 우클릭 음색 설정",
			L"MIDI %d  音色 %d（PC#%d）Bank %d/%d 已放在开头。中途请移动红条后点左侧音色行，或右键“音色设置”",
			L"MIDI %d  الطابع %d (PC#%d) Bank %d/%d في البداية. لاحقًا حرّك الشريط الأحمر ثم صف الطابع، أو انقر يمينًا إعدادات الطابع",
			L"MIDI %d  тембр %d (PC#%d) Bank %d/%d в начале. Дальше: сдвиньте красную черту и строку тембра, или ПКМ «Настройки тембра»",
			L"MIDI %d  Klang %d (PC#%d) Bank %d/%d am Anfang. Später: rote Linie verschieben und Klangzeile, oder Rechtsklick Klang-Einstellungen",
			L"MIDI %d  timbre %d (PC#%d) Bank %d/%d no início. Depois: mova a barra vermelha e a linha Timbre, ou clique direito Ajustes de timbre",
			L"MIDI %d  klank %d (PC#%d) Bank %d/%d aan het begin. Later: rode balk verplaatsen en klankrij, of rechtsklik Klankinstellingen",
			L"MIDI %d  barwa %d (PC#%d) Bank %d/%d na początku. Dalej: przesuń czerwoną kreskę i wiersz barwy, albo PPM Ustawienia barwy",
			L"MIDI %d  tını %d (PC#%d) Bank %d/%d başa kondu. Sonra: kırmızı çizgiyi kaydırıp tını satırı, veya sağ tık Tını ayarları"),
			ch0 + 1, prog, prog + 1, msb, lsb);
	else
		st.Format(LL14(
			L"MIDI %d  音色 %d（PC#%d）Bank %d/%d を %d小節 %d拍 に置きました",
			L"MIDI %d  tone %d (PC#%d) Bank %d/%d at bar %d beat %d",
			L"MIDI %d  timbre %d (PC#%d) Bank %d/%d à la mesure %d temps %d",
			L"MIDI %d  timbro %d (PC#%d) Bank %d/%d a battuta %d tempo %d",
			L"MIDI %d  timbre %d (PC#%d) Bank %d/%d en compás %d pulso %d",
			L"MIDI %d  음색 %d(PC#%d) Bank %d/%d 을 %d마디 %d박에 두었습니다",
			L"MIDI %d  音色 %d（PC#%d）Bank %d/%d 已放到第 %d 小节第 %d 拍",
			L"MIDI %d  الطابع %d (PC#%d) Bank %d/%d عند مازورة %d نبضة %d",
			L"MIDI %d  тембр %d (PC#%d) Bank %d/%d на такте %d доле %d",
			L"MIDI %d  Klang %d (PC#%d) Bank %d/%d bei Takt %d Schlag %d",
			L"MIDI %d  timbre %d (PC#%d) Bank %d/%d no compasso %d tempo %d",
			L"MIDI %d  klank %d (PC#%d) Bank %d/%d bij maat %d tel %d",
			L"MIDI %d  barwa %d (PC#%d) Bank %d/%d w takcie %d na %d",
			L"MIDI %d  tını %d (PC#%d) Bank %d/%d ölçü %d vuruş %d"),
			ch0 + 1, prog, prog + 1, msb, lsb, bar, beat);
	m_status.SetWindowText(st);
}

void CSasamiMidiScoreDlg::SyncVstBindsFromLive()
{
	__try {
		for (int i = 1; i <= 32; i++) {
			if (!VstLivePartIsLoaded(i)) continue;
			wchar_t path[520];
			path[0] = 0;
			if (!VstLivePartGetPath(i, path, 520) || !path[0]) continue;
			wcsncpy_s(m_doc.bind.vstPath[i - 1], path, _TRUNCATE);
			m_doc.bind.isMpw3 = 1;
			ScMidiSetVstLabel(&m_ui, i - 1, path);
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		/* VST engine may not be ready — leave binds as-is */
	}
	if (m_trackRc.Width() > 0)
		InvalidateRect(m_trackRc, FALSE);
}

void CSasamiMidiScoreDlg::SyncFxBindsToLive()
{
	__try {
		for (int ch = 0; ch < 32; ++ch) {
			for (int sl = 0; sl < ScMidiFxBind::SC_FX_SLOTS; ++sl) {
				const wchar_t* path = m_doc.fxBind.fxPath[ch][sl];
				if (!path[0]) continue;
				wchar_t cur[520] = {};
				int already = 0;
				if (VstLiveFxIsLoaded(ch + 1, sl) &&
					VstLiveFxGetPath(ch + 1, sl, cur, 520) && cur[0] &&
					_wcsicmp(cur, path) == 0) {
					already = 1;
				} else {
					const size_t n = wcslen(path);
					const int is3 = (n >= 5 && _wcsicmp(path + n - 5, L".vst3") == 0) ? 1 : 0;
					if (VstLiveLoadFx(ch + 1, sl, path, is3) != 0)
						continue;
				}
				VstLiveFxSetBypass(ch + 1, sl, m_doc.fxBind.fxBypass[ch][sl]);
				if (!already && m_doc.fxBind.fxStateLen[ch][sl] && m_doc.fxBind.fxState[ch][sl])
					VstLiveFxApplyState(ch + 1, sl, m_doc.fxBind.fxState[ch][sl],
						(int)m_doc.fxBind.fxStateLen[ch][sl]);
			}
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
	}
}

LRESULT CSasamiMidiScoreDlg::OnDeferredSession(WPARAM, LPARAM)
{
	m_status.SetWindowText(LL14(L"前回のセッションを読み込んでいます…", L"Loading the last session…",
		L"Chargement de la session…", L"Caricamento sessione…", L"Cargando la sesión…",
		L"마지막 세션 읽는 중…", L"正在读取上次会话…", L"جارٍ تحميل الجلسة…", L"Загрузка сессии…",
		L"Letzte Sitzung wird geladen…", L"A carregar a sessão…", L"Laatste sessie laden…",
		L"Wczytywanie sesji…", L"Son oturum yükleniyor…"));
	PullDocFromText();
	if (m_doc.evCount <= 0) {
		ScMidiDoc* tmp = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
		if (tmp) {
			if (ScSessionLoadLastMidi(tmp, NULL, 0))
				LoadFromDoc(*tmp, 0);
			ScMidiDocClear(tmp);
			HeapFree(GetProcessHeap(), 0, tmp);
		}
	}
	SyncMeterFromDoc();
	RefreshProgLabels();
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
	PostMessage(WM_APP + 61, 0, 0);
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnDeferredInit(WPARAM, LPARAM)
{
	SetupTooltips();
	__try {
		SyncVstBindsFromLive();
		SyncFxBindsToLive();
		RefreshProgLabels();
	} __except (EXCEPTION_EXECUTE_HANDLER) {
	}
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
	/* Start ednotify poll only after the window is fully up (not during Create). */
	VstLiveEditorSetNotifyHwnd(m_hWnd);
	SetTimer(9122, 250, NULL);
	SetTimer(9125, 50, NULL);
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnDeferredPushText(WPARAM, LPARAM)
{
	PushDocToText();
	return 0;
}

void CSasamiMidiScoreDlg::OpenVstForPart(int part1to32, int editorOnly)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (GetCapture() == this) ReleaseCapture();
	SyncVstBindsFromLive();

	/* editorOnly unused: tone / note-props always go Assign → editor (no menu).
	   Right-click track uses ScVstShowPartMenu separately. */
	(void)editorOnly;

	const int assignRc = ScVstAssignToneForPart(this, part1to32, &m_doc.bind,
		ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, part1to32 - 1, m_ui.markerTick));
	const int ok = (assignRc != 0) ? 1 : 0;

	wchar_t path[520];
	path[0] = 0;
	if (VstLivePartIsLoaded(part1to32) && VstLivePartGetPath(part1to32, path, 520) && path[0]) {
		wcsncpy_s(m_doc.bind.vstPath[part1to32 - 1], path, _TRUNCATE);
		m_doc.bind.isMpw3 = 1;
		ScMidiSetVstLabel(&m_ui, part1to32 - 1, path);
		m_doc.bind.vstForceCh[part1to32 - 1] = VstLiveSendChannel(part1to32);
	} else if (!m_doc.bind.vstPath[part1to32 - 1][0]) {
		ScMidiSetVstLabel(&m_ui, part1to32 - 1, NULL);
	} else {
		ScMidiSetVstLabel(&m_ui, part1to32 - 1, m_doc.bind.vstPath[part1to32 - 1]);
	}
	if (m_doc.bind.vstPath[part1to32 - 1][0])
		ScMidiSetVstLabel(&m_ui, part1to32 - 1, m_doc.bind.vstPath[part1to32 - 1]);
	/* Tone map OK → score BANK/PROG only. MML sync deferred (never during EndDialog). */
	if (ok) {
		ApplyBindProgToScore(part1to32 - 1, m_ui.markerTick);
		KillTimer(9124);
		SetTimer(9124, 100, NULL);
		if (m_bodyRc.Width() > 0)
			InvalidateRect(m_bodyRc, FALSE);
	}
	if (!ok) {
		CString st;
		if (VstLivePartIsLoaded(part1to32))
			st.Format(L"MIDI %d tone cancelled", part1to32);
		else
			st.Format(L"MIDI %d tone cleared / cancelled", part1to32);
		m_status.SetWindowText(st);
	}
	InvalidateRect(m_trackRc, FALSE);
	/* Auto-open editor ONLY for dedicated VST3 (return 2). Tone-map / SC-VA VST2
	   (return 1) must never open editor — effEditOpen / Host32 freezes on 入力. */
	if (assignRc == 2 && VstLivePartIsLoaded(part1to32) && path[0]) {
		const size_t n = wcslen(path);
		const int isVst3 = (n >= 5 && _wcsicmp(path + n - 5, L".vst3") == 0) ? 1 : 0;
		if (isVst3) {
			m_pendingEdOpenPart = part1to32;
			KillTimer(9123);
			SetTimer(9123, 400, NULL);
		}
	}
}

LRESULT CSasamiMidiScoreDlg::OnDeferredProgLabels(WPARAM w, LPARAM)
{
	const int part = (int)w;
	/* Never PROGRAMS IPC from UI timers — freezes Host32 (tone map / preview). */
	(void)part;
	RefreshProgLabels();
	if (m_trackRc.Width() > 0)
		InvalidateRect(m_trackRc, FALSE);
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnDeferredOpenVst(WPARAM w, LPARAM l)
{
	const int part = (int)w;
	(void)l;
	if (part < 1 || part > 32) return 0;
	if (!::IsWindow(m_hWnd)) return 0;
	KillTimer(9122);
	m_status.SetWindowText(LL14(L"VSTエディタを開いています…", L"Opening VST editor…", L"Ouverture de l’éditeur VST…", L"Apertura editor VST…", L"Abriendo editor VST…", L"VST 편집기 여는 중…", L"正在打开 VST 编辑器…", L"جارٍ فتح محرر VST…", L"Открытие редактора VST…", L"VST-Editor wird geöffnet…", L"Abrindo editor VST…", L"VST-editor openen…", L"Otwieranie edytora VST…", L"VST düzenleyici açılıyor…"));
	VstLiveEditorOpenAsync(part);
	m_status.SetWindowText(LL14(L"VSTエディタ要求 — Home/MediaBay で音色を選び閉じると @VSTSTATEB64", L"VST editor requested — pick a tone in Home/MediaBay; closing writes @VSTSTATEB64", L"Éditeur VST demandé — choisir un timbre dans Home/MediaBay ; fermer écrit @VSTSTATEB64", L"Editor VST richiesto — scegli un suono in Home/MediaBay; chiudendo scrive @VSTSTATEB64", L"Editor VST solicitado — elige un tono en Home/MediaBay; al cerrar escribe @VSTSTATEB64", L"VST 편집기 요청 — Home/MediaBay에서 음색 선택 후 닫으면 @VSTSTATEB64", L"已请求 VST 编辑器 — 在 Home/MediaBay 选音色并关闭后写入 @VSTSTATEB64", L"طُلب محرر VST — اختر صوتًا في Home/MediaBay؛ الإغلاق يكتب @VSTSTATEB64", L"Запрошен редактор VST — выберите тембр в Home/MediaBay; закрытие пишет @VSTSTATEB64", L"VST-Editor angefordert — Klang in Home/MediaBay wählen; Schließen schreibt @VSTSTATEB64", L"Editor VST solicitado — escolha um tom em Home/MediaBay; fechar grava @VSTSTATEB64", L"VST-editor gevraagd — kies een klank in Home/MediaBay; sluiten schrijft @VSTSTATEB64", L"Poproszono edytor VST — wybierz brzmienie w Home/MediaBay; zamknięcie zapisuje @VSTSTATEB64", L"VST düzenleyici istendi — Home/MediaBay’de ton seç; kapatınca @VSTSTATEB64 yazılır"));
	SetTimer(9122, 250, NULL);
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnVstEditorClosed(WPARAM w, LPARAM l)
{
	const int part = (int)w;
	if (part < 1 || part > 32) return 0;
	const int prog = (int)l;
	m_doc.bind.isMpw3 = 1;
	wchar_t path[520];
	path[0] = 0;
	{
		if (VstLivePartGetPath(part, path, 520) && path[0]) {
			wcsncpy_s(m_doc.bind.vstPath[part - 1], path, _TRUNCATE);
			ScMidiSetVstLabel(&m_ui, part - 1, path);
		}
	}
	if (prog >= 0)
		m_doc.bind.vstProg[part - 1] = prog;
	/* Capture via close-snap / GET (SampleTank: Host32 snap only, no live getState). */
	KillTimer(9121);
	m_pendingEdClosePart = part;
	m_pendingEdCloseProg = prog;
	SetTimer(9121, 400, NULL);
	CString st;
	st.Format(L"VST editor closed — part %d (capturing state…)", part);
	m_status.SetWindowText(st);
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnVstEditorClosedUi(WPARAM w, LPARAM l)
{
	(void)l;
	const int part = (int)w;
	SetTimer(9122, 250, NULL);
	VstLiveEditorClearClosingQuiet();
	/* Do not drain SHM while song preview owns Host32 audio. */
	if (!m_ui.previewActive)
		VstLiveMonitorEnsure();
	RefreshProgLabels();
	InvalidateRect(m_trackRc, FALSE);
	if (part >= 1 && part <= 32)
		CSasamiNotePropsDlg::NotifyVstResult(part, 1);
	return 0;
}

void CSasamiMidiScoreDlg::SyncProgPropFromCh(int ch0)
{
	if (ch0 < 0 || ch0 >= 32) return;
	m_propMode = 1;
	m_curCh = ch0;
	CString s;
	int prog = m_doc.bind.vstProg[ch0];
	if (prog < 0) prog = 0;
	s.Format(L"%d", prog);
	if (m_edNote.GetSafeHwnd()) m_edNote.SetWindowText(s);
	int msb = m_doc.bind.vstBankMsb[ch0];
	if (msb < 0) msb = 0;
	s.Format(L"%d", msb);
	if (m_edGt.GetSafeHwnd()) m_edGt.SetWindowText(s);
	int lsb = m_doc.bind.vstBankLsb[ch0];
	if (lsb < 0) lsb = 0;
	s.Format(L"%d", lsb);
	if (m_edVel.GetSafeHwnd()) m_edVel.SetWindowText(s);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	InvalidateRect(CRect(0, cap, 480, max(cap + 1, m_bodyRc.top)), FALSE);
}

void CSasamiMidiScoreDlg::ApplyProgPropToCh()
{
	if (m_curCh < 0 || m_curCh >= 32) return;
	CString t;
	m_edNote.GetWindowText(t);
	int prog = _wtoi(t); if (prog < 0) prog = 0; if (prog > 127) prog = 127;
	m_edGt.GetWindowText(t);
	int msb = _wtoi(t); if (msb < 0) msb = 0; if (msb > 127) msb = 127;
	m_edVel.GetWindowText(t);
	int lsb = _wtoi(t); if (lsb < 0) lsb = 0; if (lsb > 127) lsb = 127;
	m_doc.bind.vstProg[m_curCh] = prog;
	m_doc.bind.vstBankMsb[m_curCh] = msb;
	m_doc.bind.vstBankLsb[m_curCh] = lsb;
	uint32_t tick = ScMidiPartAllowMidScoreTone(&m_doc.bind, m_curCh) ? m_ui.markerTick : 0;
	if (ScMidiApplyProgBankAt(&m_doc, m_curCh, tick, prog, msb, lsb)) {
		RefreshProgLabels();
		InvalidateRect(m_trackRc, FALSE);
		if (m_bodyRc.Width() > 0)
			InvalidateRect(m_bodyRc, FALSE);
		CString st;
		if (tick == 0)
			st.Format(L"MIDI %d  Prog %d (PC#%d)  Bank %d/%d @ start",
				m_curCh + 1, prog, prog + 1, msb, lsb);
		else
			st.Format(L"MIDI %d  Prog %d  Bank %d/%d @ tick %u",
				m_curCh + 1, prog, msb, lsb, (unsigned)tick);
		m_status.SetWindowText(st);
	}
}

void CSasamiMidiScoreDlg::EditProgForPart(int ch0)
{
	if (ch0 < 0 || ch0 >= 32) return;
	m_curCh = ch0;
	if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
	SyncProgPropFromCh(ch0);
	m_status.SetWindowText(LL14(L"Prog編集: Prog / MSB / LSB を設定して適用。Tone行でVSTを開きます。", L"Prog edit: set Prog / MSB / LSB then Apply. Tone row opens VST.", L"Édit. Prog : réglez Prog/MSB/LSB puis Appliquer. Ligne Tone ouvre le VST.", L"Modifica Prog: imposta Prog/MSB/LSB poi Applica. Riga Tone apre il VST.", L"Editar Prog: fija Prog/MSB/LSB y Aplicar. La fila Tone abre el VST.", L"Prog 편집: Prog/MSB/LSB 설정 후 적용. Tone 행에서 VST 열기.", L"Prog 编辑：设置 Prog/MSB/LSB 后应用。Tone 行打开 VST。", L"تحرير Prog: عيّن Prog/MSB/LSB ثم طبّق. صف Tone يفتح VST.", L"Правка Prog: задайте Prog/MSB/LSB и Применить. Строка Tone открывает VST.", L"Prog-Bearbeitung: Prog/MSB/LSB setzen, dann Anwenden. Tone-Zeile öffnet VST.", L"Editar Prog: defina Prog/MSB/LSB e Aplicar. Linha Tone abre o VST.", L"Prog bewerken: stel Prog/MSB/LSB in en Toepassen. Tone-rij opent VST.", L"Edycja Prog: ustaw Prog/MSB/LSB i Zastosuj. Wiersz Tone otwiera VST.", L"Prog düzenle: Prog/MSB/LSB ayarla, Uygula. Tone satırı VST açar."));
}

void CSasamiMidiScoreDlg::OnLButtonDown(UINT nFlags, CPoint point)
{
	const int capH = CCC_GetCustomCaptionHeight(m_hWnd);
	if (capH > 0 && point.y >= 0 && point.y < capH) {
		CCustomBlurDialogExBase::OnLButtonDown(nFlags, point);
		return;
	}
	/* Embedded piano-roll split: same tools as floating roll */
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
			ScMidiAddNote(&m_doc, tick, m_curCh, note, m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN / 4, 100);
			m_ui.markerTick = tick;
			PushDocToText();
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
				PushDocToText();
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
	/* Thumbs are painted in body-local space (see OnPaint) — hit-test the same way. */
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
	int lane = 0, col = 0, val = 0;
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
	if (ScStaffHitStrip(m_stripRc, &m_ui, point, &lane, &col, &val)) {
		m_ui.stripLineAnchorCol = col;
		m_ui.stripLineAnchorVal = val;
		m_ui.stripLineLane = lane;
		m_ui.strip[lane][col] = (uint8_t)val;
		ScStaffLiveTouchStrip(m_curCh, m_ui.stripKind[lane], val);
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
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[snapTr] = 1;
		savedata.sasamiMidiPartMask = ScStaffPackPartMask(&m_ui);
		InvalidateRect(m_bodyRc, FALSE);
	}
	int zone = SC_GAUGE_NONE;
	int tr = ScStaffHitGauge(m_trackRc, &m_ui, point, &zone);
	if (tr < 0) tr = ScStaffHitTrack(m_trackRc, &m_ui, point);
	if (tr >= 0) {
		int enTr = -1;
		if (ScStaffHitPartEnable(m_trackRc, &m_ui, point, &enTr) >= 0) {
			m_ui.visible[enTr] = m_ui.visible[enTr] ? 0 : 1;
			savedata.sasamiMidiPartMask = ScStaffPackPartMask(&m_ui);
			UpdateScrollBars();
			InvalidateRect(m_bodyRc, FALSE);
			return;
		}
		int msTr = -1;
		const int ms = ScStaffHitMuteSolo(m_trackRc, &m_ui, point, &msTr);
		if (ms && msTr >= 0) {
			if (ms == 1) m_ui.mute[msTr] ^= 1;
			else if (nFlags & MK_CONTROL) {
				/* Ctrl+S chip = exclusive solo, like most DAWs. */
				const int was = m_ui.solo[msTr];
				for (int i = 0; i < 32; i++) m_ui.solo[i] = 0;
				m_ui.solo[msTr] = was ? 0 : 1;
			} else m_ui.solo[msTr] ^= 1;
			ApplyMuteSoloToLive();
			InvalidateRect(m_trackRc, FALSE);
			return;
		}
		if (zone == SC_GAUGE_CLEF) {
			CycleClefTrack(tr);
		} else if (zone == SC_GAUGE_TONE) {
			m_curCh = tr;
			m_ch.SetCurSel(m_curCh);
			m_ui.visible[tr] = 1;
			OpenVstForPart(tr + 1);
		} else if (zone == SC_GAUGE_PROG) {
			m_curCh = tr;
			m_ch.SetCurSel(m_curCh);
			m_ui.visible[tr] = 1;
			CSasamiExcRpnDlg::OpenOwned(this, &m_doc, tr, m_ui.markerTick);
		} else {
			m_curCh = tr;
			m_ch.SetCurSel(m_curCh);
			m_ui.visible[tr] = 1;
			m_propMode = 0;
			RefreshStrip();
			SyncPropFromSel();
		}
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	PlaceOrEditAt(point);
}

void CSasamiMidiScoreDlg::OnMouseMove(UINT nFlags, CPoint point)
{
	if ((nFlags & MK_LBUTTON) && m_ui.rulerDragOn) {
		uint32_t rt = 0;
		if (ScStaffHitRulerTick(m_gridRc, &m_ui, point, &rt, m_doc.ev, m_doc.evCount)) {
			m_ui.rulerT1 = rt;
			ScStaffSelectTickRange(&m_ui, m_doc.ev, m_doc.evCount, 0, m_ui.rulerT0, m_ui.rulerT1, -1);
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
	if ((nFlags & MK_LBUTTON) && m_ui.eraseDrag) {
		int hitTr = -1;
		int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, point, &hitTr);
		int markTr = -1;
		int mark = ScStaffHitStaffMark(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, point, &markTr);
		int ctrlTr = -1;
		int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, point, &ctrlTr);
		int del = (ctrl >= 0) ? ctrl : ((mark >= 0) ? mark : hit);
		if (del >= 0) {
			ScStaffSelSetPrimary(&m_ui, del);
			ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui);
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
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
	CPoint bp(point.x - m_bodyRc.left, point.y - m_bodyRc.top);
	CRect bodyRel(0, 0, m_bodyRc.Width(), m_bodyRc.Height());
	CRect viewRel(0, 0, m_gridRc.Width(), m_trackRc.bottom - m_bodyRc.top);
	int sbDummy = 0;
	const int onScroll = ScStaffHitScroll(bodyRel, bodyRel, viewRel, &m_ui,
		max(1, m_gridRc.Width()), max(1, m_gridRc.Height()), bp, &sbDummy, m_doc.ev, m_doc.evCount);
	const int onRuler = m_gridRc.PtInRect(point) && point.y >= m_gridRc.top + ScStaffGlobalTempoBandH(&m_ui)
		&& point.y < ScStaffGridBodyTop(m_gridRc.top, &m_ui);
	int gaugeZone = SC_GAUGE_NONE;
	const int onGauge = (ScStaffHitGauge(m_trackRc, &m_ui, point, &gaugeZone) >= 0 &&
		gaugeZone != SC_GAUGE_NONE);
	const int onCtrlStrip = ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, point, NULL);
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
	} else if (onRuler) {
		::SetCursor(::LoadCursor(NULL, IDC_ARROW));
		m_ui.hoverValid = 0;
	} else if (m_gridRc.PtInRect(point) && m_blankCur &&
		(m_ui.tool == SC_TOOL_PENCIL || m_ui.tool == SC_TOOL_TEMPO) && !onScroll &&
		!onBand)
		::SetCursor(m_blankCur);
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
		int dragLane = -(m_ui.dragEv + 2000);
		int lane = 0, col = 0, val = 0;
		if (ScStaffHitStrip(m_stripRc, &m_ui, point, &lane, &col, &val)) {
			if (dragLane < 0 || dragLane >= SC_STRIP_LANES_MAX) dragLane = lane;
			ScStaffBandDragStroke(&m_ui, m_ui.strip[dragLane],
				m_ui.stripLineAnchorCol, m_ui.stripLineAnchorVal, col, val, 0);
			ScStaffLiveTouchStrip(m_curCh, m_ui.stripKind[dragLane], val);
			InvalidateRect(m_stripRc, FALSE);
		}
	} else if (m_ui.dragMode == 2 && (m_ui.nSel > 0 || m_ui.selEv >= 0) &&
		(m_ui.tool == SC_TOOL_SELECT || m_ui.tool == SC_TOOL_PENCIL)) {
		const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
		const int dTick = ((point.x - m_dragLastX) * SC_PPQN) / max(1, pxBeat);
		const int gap = ScStaffLineGap(&m_ui);
		const int dSemi = (m_dragLastY - point.y) / max(1, gap / 2);
		if (dTick || dSemi) {
			if (!m_histDragPushed) { HistPush(); m_histDragPushed = 1; }
			if (ScStaffSelMoveBy(m_doc.ev, &m_doc.evCount, &m_ui, dTick, dSemi, 0)) {
				m_dragLastX = point.x;
				m_dragLastY = point.y;
				SyncPropFromSel();
				if (dSemi) ScAuditionSelection(m_doc.ev, m_doc.evCount, &m_ui);
				InvalidateRect(m_gridRc, FALSE);
			}
		}
	} else if (m_ui.dragEv >= 0 && m_ui.dragEv < m_doc.evCount &&
		(m_ui.tool == SC_TOOL_SELECT || m_ui.tool == SC_TOOL_PENCIL)) {
		ScEvent& e = m_doc.ev[m_ui.dragEv];
		if (e.kind == SC_EV_NOTE && m_ui.dragMode == 1) {
			/* resize duration (edge drag) */
			int dx = point.x - m_ui.dragOriginX;
			int dTicks = (dx * SC_PPQN) / max(1, m_ui.pxBeat);
			int nd = (int)e.dur + dTicks;
			const int minD = SC_PPQN / 8;
			if (nd < minD) nd = minD;
			if (nd > 32000) nd = 32000;
			e.dur = (uint16_t)nd;
			m_ui.dragOriginX = point.x;
			SyncPropFromSel();
			InvalidateRect(m_gridRc, FALSE);
		}
	}
	CCustomBlurDialogExBase::OnMouseMove(nFlags, point);
}

BOOL CSasamiMidiScoreDlg::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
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

void CSasamiMidiScoreDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
	m_sbDrag = 0;
	if (m_ui.rulerDragOn) {
		ScStaffSelectTickRange(&m_ui, m_doc.ev, m_doc.evCount, 0, m_ui.rulerT0, m_ui.rulerT1, -1);
		m_ui.rulerDragOn = 0;
		SyncQuickBar();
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
			ScStaffSelectInRect(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, r, 0);
		m_ui.marqueeOn = 0;
		SyncQuickBar();
		InvalidateRect(m_bodyRc, FALSE);
	}
	m_ui.eraseDrag = 0;
	if (m_ui.dragEv == -3000) {
		if (m_ui.bandEditTrack == -2) {
			ScStaffApplyGlobalTempoToDoc(&m_doc, &m_ui);
		} else if (m_ui.bandEditTrack >= 0) {
			ScStaffApplyPartBandToDoc(&m_doc, m_ui.bandEditTrack, m_ui.bandEditKind, m_ui.bandEditBuf, &m_ui);
		}
		m_ui.bandEditTrack = -1;
		m_ui.stripLineAnchorCol = -1;
		PushDocToText();
		InvalidateRect(m_gridRc, FALSE);
		m_ui.dragEv = -1;
	} else if (m_ui.dragEv <= -2000) {
		ScStaffApplyStripToDocMidi(&m_doc, m_curCh, &m_ui);
		m_ui.stripLineAnchorCol = -1;
		m_ui.dragEv = -1;
	} else {
		m_ui.dragEv = -1;
	}
	m_ui.dragMode = 0;
	if (m_histDragPushed) {
		ScAuditionSelection(m_doc.ev, m_doc.evCount, &m_ui);
		PushDocToText();
	}
	m_histDragPushed = 0;
	ReleaseCapture();
	CCustomBlurDialogExBase::OnLButtonUp(nFlags, point);
}

void CSasamiMidiScoreDlg::OnLButtonDblClk(UINT nFlags, CPoint point)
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
		if (CSasamiSimpleInputDlg::AskNumber(this, LL14(L"テンポ", L"Tempo", L"Tempo", L"Tempo", L"Tempo",
				L"템포", L"速度", L"إيقاع", L"Темп", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"Tempo"),
			LL14(L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)",
				L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)",
				L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)", L"BPM (40–300)"),
			bpm, 40, 300, &bpm) == IDOK) {
			ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
			ScStaffBandFillHoldSegment(m_ui.globalTempoStrip, ScStaffStripColCount(&m_ui), tempoCol, bpm, 40, 255);
			ScStaffApplyGlobalTempoToDoc(&m_doc, &m_ui);
			PushDocToText();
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
			ScStaffApplyPartBandToDoc(&m_doc, bandTr, bandKind, m_ui.bandEditBuf, &m_ui);
			PushDocToText();
			InvalidateRect(m_gridRc, FALSE);
		}
		return;
	}
	/* SSW-style: Prog/Bank chips on the score timeline (right), not left track list */
	int ctrlTr = -1;
	int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, point, &ctrlTr);
	if (ctrl >= 0) {
		m_ui.selEv = ctrl;
		m_curCh = m_doc.ev[ctrl].ch;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		const ScEvent& e = m_doc.ev[ctrl];
		if (e.kind == SC_EV_PROG || e.kind == SC_EV_BANK) {
			/* 詳細パネルが開いているときだけ数値。普段は音色画面を、そのチップの位置で開く。 */
			m_ui.markerTick = e.tick;
			if (m_chromeDetail) {
				m_propMode = 1;
				EditProgForPart(m_curCh);
				m_status.SetWindowText(LL14(L"Prog/Bank 数値編集。適用でこの位置の音色が変わります。", L"Edit Prog/Bank numbers. Apply changes the tone at this spot.", L"Éditer Prog/Bank. Appliquer change le timbre ici.", L"Modifica Prog/Bank. Applica cambia il timbro qui.", L"Editar Prog/Bank. Aplicar cambia el timbre aquí.", L"Prog/Bank 숫자 편집. 적용하면 이 위치의 음색이 바뀝니다.", L"编辑 Prog/Bank。应用后此处音色会变。", L"تحرير Prog/Bank. التطبيق يغيّر الطابع هنا.", L"Правка Prog/Bank. Применить меняет тембр здесь.", L"Prog/Bank-Zahlen. Anwenden ändert den Klang hier.", L"Editar Prog/Bank. Aplicar muda o timbre aqui.", L"Prog/Bank-cijfers. Toepassen wijzigt de klank hier.", L"Edycja Prog/Bank. Zastosuj zmienia barwę tutaj.", L"Prog/Bank sayıları. Uygula buradaki tınıyı değiştirir."));
				InvalidateRect(m_gridRc, FALSE);
			} else {
				OpenVstForPart(m_curCh + 1);
			}
			return;
		}
	}
	int stripTr = -1;
	if (ScStaffPtInScoreCtrlStrip(m_gridRc, &m_ui, point, &stripTr) && stripTr >= 0) {
		const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
		const int quant = ScStaffPlaceQuant(&m_ui);
		m_ui.markerTick = ScStaffXToTick(point.x, m_ui.scrollX,
			ScStaffGridLeftPx(m_gridRc.left, &m_ui, m_doc.ev, m_doc.evCount),
			pxBeat, quant, &m_ui, m_doc.ev, m_doc.evCount);
		m_curCh = stripTr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[stripTr] = 1;
		OpenVstForPart(stripTr + 1);
		return;
	}
	int hitTr = -1;
	int hit = ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, point, &hitTr);
	if (hit >= 0) {
		m_ui.selEv = hit;
		m_curCh = m_doc.ev[hit].ch;
		m_ch.SetCurSel(m_curCh);
		OpenNotePropsForSel();
	} else {
		int zone = SC_GAUGE_NONE;
		int tr = ScStaffHitGauge(m_trackRc, &m_ui, point, &zone);
		if (tr < 0) tr = ScStaffHitTrack(m_trackRc, &m_ui, point);
		if (tr >= 0) {
			/* Left list: Tone opens VST; Prog row is summary only (edit chips on score). */
			if (zone == SC_GAUGE_CLEF) {
				CycleClefTrack(tr);
			} else if (zone == SC_GAUGE_TONE) OpenVstForPart(tr + 1);
			else if (zone == SC_GAUGE_PROG) {
				m_curCh = tr;
				m_ch.SetCurSel(m_curCh);
				CSasamiExcRpnDlg::OpenOwned(this, &m_doc, tr, m_ui.markerTick);
			} else
				OpenVstForPart(tr + 1);
		}
	}
	CCustomBlurDialogExBase::OnLButtonDblClk(nFlags, point);
}

BOOL CSasamiMidiScoreDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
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
		CString s;
		s.Format(LL14(
			L"ズーム %d px/拍  譜表 %d%%  Fit%s", L"Zoom %d px/beat  staff %d%%  Fit%s",
			L"Zoom %d px/temps  portée %d%%  Fit%s", L"Zoom %d px/battuta  pentagramma %d%%  Fit%s",
			L"Zoom %d px/pulso  pentagrama %d%%  Fit%s", L"줌 %d px/박  보표 %d%%  Fit%s",
			L"缩放 %d px/拍  谱表 %d%%  Fit%s", L"تكبير %d بكسل/نبضة  مدرج %d%%  Fit%s",
			L"Масштаб %d px/доля  стан %d%%  Fit%s", L"Zoom %d px/Schlag  System %d%%  Fit%s",
			L"Zoom %d px/pulso  pauta %d%%  Fit%s", L"Zoom %d px/tel  notenbalk %d%%  Fit%s",
			L"Zoom %d px/takt  pięciolinia %d%%  Fit%s", L"Yakınlaştır %d px/vuruş  dizek %d%%  Fit%s"),
			m_ui.pxBeat, m_ui.staffScale, m_ui.snapFit ? L"ON" : L"OFF");
		PersistUiGeom();
		m_status.SetWindowText(s);
		UpdateScrollBars();
	} else if (nFlags & MK_SHIFT) {
		m_ui.scrollX -= (zDelta / WHEEL_DELTA) * m_ui.pxBeat * 2;
		if (m_ui.scrollX < 0) m_ui.scrollX = 0;
		UpdateScrollBars();
	} else {
		/* default: vertical (Cubase/SSW-like); Shift = horizontal */
		m_ui.scrollY -= (zDelta / WHEEL_DELTA) * max(12, ScStaffH(&m_ui) / 2);
		if (m_ui.scrollY < 0) m_ui.scrollY = 0;
		UpdateScrollBars();
	}
	InvalidateRect(m_bodyRc, FALSE);
	return TRUE;
}

void CSasamiMidiScoreDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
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
	/* Do not forward to base — parent GDI must not steal score scroll. */
}

void CSasamiMidiScoreDlg::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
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

void CSasamiMidiScoreDlg::OnCbnSelchangeCh()
{
	int s = m_ch.GetCurSel();
	if (s >= 0 && s < SC_MIDI_CH) {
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

void CSasamiMidiScoreDlg::OnBnClickedPencil()
{
	m_ui.tool = SC_TOOL_PENCIL;
	m_ui.helpTopic = SC_HELP_PENCIL;
	UpdateNoteCursor();
	UpdateHelpBar();
}

void CSasamiMidiScoreDlg::OnBnClickedErase()
{
	m_ui.tool = SC_TOOL_ERASER;
	m_ui.helpTopic = SC_HELP_ERASER;
	UpdateNoteCursor();
	UpdateHelpBar();
}

void CSasamiMidiScoreDlg::OnBnClickedSel()
{
	m_ui.tool = SC_TOOL_SELECT;
	m_ui.helpTopic = SC_HELP_SELECT;
	UpdateNoteCursor();
	UpdateHelpBar();
}

void CSasamiMidiScoreDlg::ApplyDurUi()
{
	m_placeRest = m_ui.placeRest;
	m_accidental = m_ui.placeAccidental;
	UpdateNoteCursor();
	UpdateHelpBar();
	wchar_t st[96];
	ScStaffFormatDurationStatus(st, 96, &m_ui);
	m_status.SetWindowText(st);
	InvalidateRect(m_gridRc, FALSE);
	SyncDurToolbar();
}

void CSasamiMidiScoreDlg::SyncDurToolbar()
{
	const int base = m_ui.baseDur > 0 ? m_ui.baseDur : SC_PPQN;
	auto mark = [](CCustomStandardButton& b, int on) {
		if (!b.GetSafeHwnd()) return;
		b.Invalidate(FALSE);
		(void)on;
	};
	mark(m_dvWhole, base == SC_PPQN * 4);
	mark(m_dvHalf, base == SC_PPQN * 2);
	mark(m_dvQuarter, base == SC_PPQN);
	mark(m_dv8, base == SC_PPQN / 2);
	mark(m_dv16, base == SC_PPQN / 4);
	mark(m_dv32, base == SC_PPQN / 8);
	if (m_snap.GetSafeHwnd())
		m_snap.SetCurSel(m_ui.snapFit ? 0 : 1);
	if (m_zoom.GetSafeHwnd()) {
		const int px = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
		int sel = 2;
		if (px <= 16) sel = 0;
		else if (px <= 22) sel = 1;
		else if (px <= 34) sel = 2;
		else if (px <= 48) sel = 3;
		else if (px <= 64) sel = 4;
		else if (px <= 100) sel = 5;
		else sel = 6;
		m_zoom.SetCurSel(sel);
	}
}

void CSasamiMidiScoreDlg::OnDurButton(UINT id)
{
	const int i = (int)id - IDC_SAE_DV_BASE;
	static const int kBase[] = {
		SC_PPQN * 4, SC_PPQN * 2, SC_PPQN, SC_PPQN / 2, SC_PPQN / 4, SC_PPQN / 8
	};
	if (i < 0 || i >= 6) return;
	m_ui.baseDur = kBase[i];
	ScStaffRecomputePlaceDur(&m_ui);
	m_ui.helpTopic = m_ui.placeRest ? SC_HELP_REST : SC_HELP_PAL_NOTE;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnDvDot()
{
	m_ui.dotted = m_ui.dotted ? 0 : 1;
	ScStaffRecomputePlaceDur(&m_ui);
	m_ui.helpTopic = m_ui.placeRest ? SC_HELP_REST : SC_HELP_PAL_NOTE;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnDvTriplet()
{
	m_ui.tuplet = (m_ui.tuplet == 3) ? 0 : 3;
	m_ui.triplet = (m_ui.tuplet == 3) ? 1 : 0;
	ScStaffRecomputePlaceDur(&m_ui);
	m_ui.helpTopic = m_ui.tuplet ? SC_HELP_TUPLET : SC_HELP_PAL_NOTE;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnDvRest()
{
	m_ui.placeRest = m_ui.placeRest ? 0 : 1;
	m_placeRest = m_ui.placeRest;
	m_ui.helpTopic = m_ui.placeRest ? SC_HELP_REST : SC_HELP_PAL_NOTE;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnDvTie()
{
	m_ui.tool = SC_TOOL_TIE;
	m_ui.helpTopic = SC_HELP_TIE;
	UpdateNoteCursor();
	UpdateHelpBar();
}

void CSasamiMidiScoreDlg::OnAccSharp()
{
	m_accidental = (m_accidental == 1) ? 0 : 1;
	m_ui.placeAccidental = m_accidental;
	m_ui.helpTopic = SC_HELP_ACCIDENTAL;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnAccNatural()
{
	m_accidental = 0;
	m_ui.placeAccidental = 0;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnAccFlat()
{
	m_accidental = (m_accidental == -1) ? 0 : -1;
	m_ui.placeAccidental = m_accidental;
	m_ui.helpTopic = SC_HELP_ACCIDENTAL;
	ApplyDurUi();
}

void CSasamiMidiScoreDlg::OnBnKeySig()
{
	CRect r;
	if (m_btnKeySig.GetSafeHwnd()) m_btnKeySig.GetWindowRect(&r);
	else GetWindowRect(&r);
	CSasamiLayoutPaletteDlg* pal = CSasamiLayoutPaletteDlg::OpenNear(this, CPoint(r.left, r.bottom));
	if (pal) pal->FocusKeyTab();
}

static int ScorePlugFileOk(const wchar_t* dll)
{
	if (!dll || !dll[0]) return 0;
	const DWORD a = GetFileAttributesW(dll);
	if (a == INVALID_FILE_ATTRIBUTES) return 0;
	if (a & FILE_ATTRIBUTE_DIRECTORY) return 0;
	return 1;
}

void CSasamiMidiScoreDlg::DropAutoPlugParts()
{
	if (m_autoPlug[0]) {
		VstLiveMonitorStop();
		for (int i = 0; i < 32; ++i) {
			if (_wcsicmp(m_doc.bind.vstPath[i], m_autoPlug) != 0) continue;
			if (VstLivePartIsLoaded(i + 1))
				VstLiveUnloadPart(i + 1);
			m_doc.bind.vstPath[i][0] = 0;
			m_doc.bind.vstProg[i] = -1;
			m_doc.bind.vstBankMsb[i] = -1;
			m_doc.bind.vstBankLsb[i] = -1;
			m_doc.bind.vstForceCh[i] = -1;
			ScMidiVstBindSetState(&m_doc.bind, i, NULL, 0, NULL, 0);
			ScMidiSetVstLabel(&m_ui, i, NULL);
		}
		m_autoPlug[0] = 0;
		VstLiveMonitorEnsure();
	}
	int any = 0;
	for (int i = 0; i < 32; ++i)
		if (m_doc.bind.vstPath[i][0]) any = 1;
	m_doc.bind.isMpw3 = any;
}

void CSasamiMidiScoreDlg::ClearScorePlugAssign()
{
	VstLiveMonitorStop();
	for (int p = 1; p <= 32; ++p) {
		if (VstLivePartIsLoaded(p))
			VstLiveUnloadPart(p);
	}
	for (int i = 0; i < 32; ++i) {
		m_doc.bind.vstPath[i][0] = 0;
		m_doc.bind.vstProg[i] = -1;
		m_doc.bind.vstBankMsb[i] = -1;
		m_doc.bind.vstBankLsb[i] = -1;
		m_doc.bind.vstForceCh[i] = -1;
		ScMidiVstBindSetState(&m_doc.bind, i, NULL, 0, NULL, 0);
		m_ui.vstLabel[i][0] = 0;
		m_ui.vstIsVst3[i] = 0;
	}
	m_autoPlug[0] = 0;
	m_doc.bind.isMpw3 = 0;
	m_doc.bind.dualPort = 0;
	VstLiveMonitorEnsure();
}

int CSasamiMidiScoreDlg::ScoreOutHasAssign() const
{
	for (int i = 0; i < 32; ++i) {
		if (m_doc.bind.vstPath[i][0]) return 1;
		if (m_ui.vstLabel[i][0]) return 1;
	}
	for (int p = 1; p <= 32; ++p) {
		if (VstLivePartIsLoaded(p)) return 1;
	}
	return 0;
}

void CSasamiMidiScoreDlg::PaintRouteLabels(const wchar_t* text)
{
	for (int i = 0; i < 32; ++i) {
		if (m_doc.bind.vstPath[i][0]) continue;
		if (!text || !text[0]) {
			if (wcscmp(m_ui.vstLabel[i], L"FM MIDI") == 0 || wcscmp(m_ui.vstLabel[i], L"MIDI Mapper") == 0)
				m_ui.vstLabel[i][0] = 0;
			continue;
		}
		wcsncpy_s(m_ui.vstLabel[i], text, _TRUNCATE);
		m_ui.vstIsVst3[i] = 0;
	}
}

static int ChHasMusic(const ScMidiDoc& d, int ch)
{
	for (int i = 0; i < d.evCount; i++) {
		if ((int)d.ev[i].ch != ch) continue;
		const uint8_t k = d.ev[i].kind;
		if (k == SC_EV_NOTE || k == SC_EV_PROG || k == SC_EV_BANK || k == SC_EV_DRUM)
			return 1;
	}
	return 0;
}

static void WantMapBank(int xg, int drum, int* msb, int* lsb)
{
	if (drum) {
		*msb = xg ? 127 : 0;
		*lsb = 0;
	} else if (xg) {
		*msb = 0;
		*lsb = 0;
	} else {
		*msb = 0;
		*lsb = 4;
	}
}

int CSasamiMidiScoreDlg::StampMapTones(int xg, int forceBank)
{
	struct Want {
		int ch, prog, msb, lsb, write;
	};
	Want w[32];
	int n = 0;
	int writes = 0;
	for (int ch = 0; ch < 32; ch++) {
		if (!ChHasMusic(m_doc, ch)) continue;
		const int drum = ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, ch, 0);
		int headProg = -1, anyProg = -1, hasBank = 0, hm = 0, hl = 0;
		uint32_t anyTick = 0xFFFFFFFFu;
		for (int i = 0; i < m_doc.evCount; i++) {
			if ((int)m_doc.ev[i].ch != ch) continue;
			if (m_doc.ev[i].kind == SC_EV_PROG) {
				if (m_doc.ev[i].tick < anyTick) {
					anyTick = m_doc.ev[i].tick;
					anyProg = (int)m_doc.ev[i].a;
				}
				if (m_doc.ev[i].tick == 0)
					headProg = (int)m_doc.ev[i].a;
			} else if (m_doc.ev[i].kind == SC_EV_BANK && m_doc.ev[i].tick == 0) {
				hasBank = 1;
				hm = (int)m_doc.ev[i].a;
				hl = (int)m_doc.ev[i].b;
			}
		}
		int prog = (headProg >= 0) ? headProg : anyProg;
		if (prog < 0)
			prog = drum ? 0 : ((m_ui.clef[ch] == 1) ? 33 : 0);
		if (prog < 0) prog = 0;
		if (prog > 127) prog = 127;
		int msb = 0, lsb = 0;
		WantMapBank(xg ? 1 : 0, drum, &msb, &lsb);
		int write = 0;
		if (headProg < 0 || headProg != prog) write = 1;
		if (!hasBank) write = 1;
		else if (forceBank && (hm != msb || hl != lsb)) write = 1;
		if (!forceBank && headProg >= 0 && hasBank) {
			/* 既にある先頭音色は残す。足りないパートだけ足す。 */
			write = (headProg < 0 || !hasBank) ? 1 : 0;
			prog = headProg;
			msb = hm;
			lsb = hl;
		}
		w[n].ch = ch;
		w[n].prog = prog;
		w[n].msb = msb;
		w[n].lsb = lsb;
		w[n].write = write;
		if (write) writes = 1;
		n++;
	}
	if (n <= 0) return 0;
	if (writes) HistPush();
	for (int i = 0; i < n; i++) {
		if (!w[i].write) continue;
		ScMidiApplyProgBankAt(&m_doc, w[i].ch, 0, w[i].prog, w[i].msb, w[i].lsb);
	}
	RefreshProgLabels();
	InvalidateRect(m_trackRc, FALSE);
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
	PushDocToText();
	RefreshBoundRoll();
	return n;
}

int CSasamiMidiScoreDlg::ApplyScoreOut(int sel)
{
	if (sel < 0 || sel > 4) sel = 0;
	if (sel == 0) {
		/* 未接続へ戻しても、パートに入っている音源はそのまま残す。 */
		ScStaffSetScoreOut(SC_OUT_NONE);
		if (ScoreOutHasAssign())
			m_status.SetWindowText(LL14(L"未接続に戻しました。パートの音源設定はそのままです。", L"Disconnected. Part output settings stay as they are.", L"Déconnecté. Les sorties des parties restent.", L"Scollegato. Le uscite delle parti restano.", L"Desconectado. Las salidas de las partes se quedan.",
				L"미연결로 돌렸습니다. 파트 음원 설정은 그대로입니다.", L"已回到未连接。各声部的音源设置保持原样。", L"عاد غير متصل. إعدادات خرج الأجزاء تبقى.", L"Снова не подключено. Настройки партий сохранены.", L"Wieder unverbunden. Part-Ausgänge bleiben.", L"Desligado. As saídas das partes ficam.", L"Weer niet verbonden. Partij-uitgangen blijven.", L"Znowu niepołączone. Ustawienia partii zostają.", L"Yine bağlı değil. Parti çıkışları duruyor."));
		else
			m_status.SetWindowText(LL14(L"音源は未接続です。", L"Output is not connected.", L"Sortie non connectée.", L"Uscita non collegata.", L"Salida sin conexión.",
				L"음원이 연결되지 않았습니다.", L"音源未连接。", L"الخرج غير متصل.", L"Выход не подключен.", L"Ausgang nicht verbunden.", L"Saída desligada.", L"Uitgang niet verbonden.", L"Wyjście niepołączone.", L"Çıkış bağlı değil."));
		Invalidate(FALSE);
		return 1;
	}
	if (sel == 3 || sel == 4) {
		ClearScorePlugAssign();
		if (sel == 3) PaintRouteLabels(L"FM MIDI");
		else PaintRouteLabels(L"MIDI Mapper");
		ScStaffSetScoreOut(sel == 3 ? SC_OUT_FMMIDI : SC_OUT_MAPPER);
		if (sel == 3)
			m_status.SetWindowText(LL14(L"FM MIDI（kbsasami）で試し再生します。音色は VST2 の音色画面で選べます。", L"Preview uses FM MIDI (kbsasami). Pick tones in the VST2 tone UI.", L"Aperçu via FM MIDI (kbsasami). Timbres dans l'UI VST2.", L"Anteprima con FM MIDI (kbsasami). Toni nell'UI VST2.", L"Vista previa con FM MIDI (kbsasami). Tonos en la UI VST2.",
				L"FM MIDI(kbsasami)로 미리듣기. 음색은 VST2 음색 화면.", L"用 FM MIDI（kbsasami）试听。音色在 VST2 音色界面里选。", L"المعاينة عبر FM MIDI (kbsasami). اختر النغمة من واجهة VST2.", L"Превью через FM MIDI (kbsasami). Тембр — в окне VST2.", L"Vorschau über FM MIDI (kbsasami). Klang in der VST2-Ansicht.", L"Prévia com FM MIDI (kbsasami). Timbre na UI VST2.", L"Voorbeeld via FM MIDI (kbsasami). Klank in de VST2-weergave.", L"Podgląd przez FM MIDI (kbsasami). Barwa w oknie VST2.", L"FM MIDI (kbsasami) ile önizleme. Ses VST2 ekranından."));
		else
			m_status.SetWindowText(LL14(L"MIDI Mapper で試し再生します。音色は VST2 の音色画面で選べます。", L"Preview uses MIDI Mapper. Pick tones in the VST2 tone UI.", L"Aperçu via MIDI Mapper. Timbres dans l'UI VST2.", L"Anteprima con MIDI Mapper. Toni nell'UI VST2.", L"Vista previa con MIDI Mapper. Tonos en la UI VST2.",
				L"MIDI Mapper로 미리듣기. 음색은 VST2 음색 화면.", L"用 MIDI Mapper 试听。音色在 VST2 音色界面里选。", L"المعاينة عبر MIDI Mapper. اختر النغمة من واجهة VST2.", L"Превью через MIDI Mapper. Тембр — в окне VST2.", L"Vorschau über MIDI Mapper. Klang in der VST2-Ansicht.", L"Prévia com MIDI Mapper. Timbre na UI VST2.", L"Voorbeeld via MIDI Mapper. Klank in de VST2-weergave.", L"Podgląd przez MIDI Mapper. Barwa w oknie VST2.", L"MIDI Mapper ile önizleme. Ses VST2 ekranından."));
		Invalidate(FALSE);
		return 1;
	}
	const wchar_t* dll = (sel == 1) ? savedata.vstMultiDll : savedata.vstExtraPath;
	if (!ScorePlugFileOk(dll)) {
		m_status.SetWindowText(sel == 1
			? LL14(L"設定の GS VST が空なので、未接続のままです。", L"The GS VST in Settings is empty, so output stays disconnected.", L"Le VST GS des réglages est vide : sortie non connectée.", L"Il VST GS delle impostazioni è vuoto: uscita non collegata.", L"El VST GS de los ajustes está vacío: sigue sin conexión.",
				L"설정의 GS VST가 비어 미연결입니다.", L"设置里的 GS VST 为空，保持未连接。", L"VST GS في الإعدادات فارغ، الخرج غير متصل.", L"GS VST в настройках пуст, выход не подключен.", L"Das GS-VST in den Einstellungen ist leer, der Ausgang bleibt unverbunden.", L"O VST GS das definições está vazio: continua desligado.", L"De GS-VST in de instellingen is leeg, de uitgang blijft los.", L"GS VST w ustawieniach jest puste, wyjście zostaje niepołączone.", L"Ayarlardaki GS VST boş, çıkış bağlı değil.")
			: LL14(L"設定の XG VST が空なので、未接続のままです。", L"The XG VST in Settings is empty, so output stays disconnected.", L"Le VST XG des réglages est vide : sortie non connectée.", L"Il VST XG delle impostazioni è vuoto: uscita non collegata.", L"El VST XG de los ajustes está vacío: sigue sin conexión.",
				L"설정의 XG VST가 비어 미연결입니다.", L"设置里的 XG VST 为空，保持未连接。", L"VST XG في الإعدادات فارغ، الخرج غير متصل.", L"XG VST в настройках пуст, выход не подключен.", L"Das XG-VST in den Einstellungen ist leer, der Ausgang bleibt unverbunden.", L"O VST XG das definições está vazio: continua desligado.", L"De XG-VST in de instellingen is leeg, de uitgang blijft los.", L"XG VST w ustawieniach jest puste, wyjście zostaje niepołączone.", L"Ayarlardaki XG VST boş, çıkış bağlı değil."));
		return 0;
	}
	DropAutoPlugParts();
	VstLiveMonitorStop();
	for (int p = 1; p <= 32; ++p)
		if (VstLivePartIsLoaded(p)) VstLiveUnloadPart(p);
	const wchar_t* base = wcsrchr(dll, L'\\');
	base = base ? base + 1 : dll;
	const size_t n = wcslen(dll);
	const int is3 = (n >= 5 && _wcsicmp(dll + n - 5, L".vst3") == 0) ? 1 : 0;
	VstWaitShowLoad(m_hWnd, base);
	const int ok1 = (VstLiveLoadPart(1, dll, is3) == 0);
	VstWaitHide();
	if (!ok1) {
		VstLiveMonitorEnsure();
		m_status.SetWindowText(LL14(L"VST の読み込みに失敗したので、未接続に戻しました。", L"VST failed to load, so output is disconnected again.", L"Échec du VST : sortie déconnectée.", L"Caricamento VST fallito: uscita scollegata.", L"El VST no cargó: salida desconectada.",
			L"VST를 읽지 못해 미연결로 돌렸습니다.", L"VST 加载失败，已回到未连接。", L"فشل تحميل VST، الخرج غير متصل.", L"VST не загрузился, выход снова не подключен.", L"VST-Laden fehlgeschlagen, Ausgang wieder unverbunden.", L"Falha ao carregar o VST: saída desligada.", L"VST laden mislukt, uitgang weer los.", L"Nie udało się wczytać VST, wyjście znowu niepołączone.", L"VST yüklenemedi, çıkış yine bağlı değil."));
		return 0;
	}
	for (int i = 0; i < 32; ++i) {
		wcsncpy_s(m_doc.bind.vstPath[i], dll, _TRUNCATE);
		m_doc.bind.vstProg[i] = -1;
		m_doc.bind.vstBankMsb[i] = -1;
		m_doc.bind.vstBankLsb[i] = -1;
		m_doc.bind.vstForceCh[i] = -1;
		ScMidiVstBindSetState(&m_doc.bind, i, NULL, 0, NULL, 0);
		ScMidiSetVstLabel(&m_ui, i, dll);
	}
	m_doc.bind.isMpw3 = 1;
	wcsncpy_s(m_autoPlug, dll, _TRUNCATE);
	VstWaitShowLoad(m_hWnd, base);
	const int ok17 = (VstLiveLoadPart(17, dll, is3) == 0);
	VstWaitHide();
	if (!ok17) m_doc.bind.dualPort = 0;
	else m_doc.bind.dualPort = 1;
	VstLiveMonitorEnsure();
	ScStaffSetScoreOut(sel == 1 ? SC_OUT_GS : SC_OUT_XG);
	const int stamped = StampMapTones(sel == 2 ? 1 : 0, 1);
	if (ok17 && stamped > 0) {
		m_status.SetWindowText(sel == 1
			? LL14(L"設定の GS VST を全32チャンネルに合わせ、各パート先頭の音色を SC-8820 にしました。", L"The GS VST from Settings is on all 32 channels. Each part starts with an SC-8820 tone.", L"Le VST GS des réglages est sur les 32 canaux. Chaque partie commence en SC-8820.", L"Il VST GS delle impostazioni è sui 32 canali. Ogni parte inizia con un tono SC-8820.", L"El VST GS de los ajustes está en los 32 canales. Cada parte empieza con un tono SC-8820.",
				L"설정의 GS VST를 32채널에 맞추고, 각 파트 앞에 SC-8820 음색을 넣었습니다.", L"已把设置里的 GS VST 套到全部 32 通道，各声部开头是 SC-8820 音色。", L"VST GS من الإعدادات على 32 قناة. بداية كل جزء بنغمة SC-8820.", L"GS VST из настроек на всех 32 каналах. В начале каждой партии тембр SC-8820.", L"Das GS-VST aus den Einstellungen liegt auf allen 32 Kanälen. Jeder Part beginnt mit einem SC-8820-Klang.", L"O VST GS das definições está nos 32 canais. Cada parte começa com um timbre SC-8820.", L"De GS-VST uit de instellingen staat op alle 32 kanalen. Elke partij begint met een SC-8820-klank.", L"GS VST z ustawień jest na wszystkich 32 kanałach. Każda partia zaczyna się barwą SC-8820.", L"Ayarlardaki GS VST 32 kanala yazıldı. Her parti SC-8820 sesiyle başlar.")
			: LL14(L"設定の XG VST を全32チャンネルに合わせ、各パート先頭の音色を XG にしました。", L"The XG VST from Settings is on all 32 channels. Each part starts with an XG tone.", L"Le VST XG des réglages est sur les 32 canaux. Chaque partie commence en XG.", L"Il VST XG delle impostazioni è sui 32 canali. Ogni parte inizia con un tono XG.", L"El VST XG de los ajustes está en los 32 canales. Cada parte empieza con un tono XG.",
				L"설정의 XG VST를 32채널에 맞추고, 각 파트 앞에 XG 음색을 넣었습니다.", L"已把设置里的 XG VST 套到全部 32 通道，各声部开头是 XG 音色。", L"VST XG من الإعدادات على 32 قناة. بداية كل جزء بنغمة XG.", L"XG VST из настроек на всех 32 каналах. В начале каждой партии тембр XG.", L"Das XG-VST aus den Einstellungen liegt auf allen 32 Kanälen. Jeder Part beginnt mit einem XG-Klang.", L"O VST XG das definições está nos 32 canais. Cada parte começa com um timbre XG.", L"De XG-VST uit de instellingen staat op alle 32 kanalen. Elke partij begint met een XG-klank.", L"XG VST z ustawień jest na wszystkich 32 kanałach. Każda partia zaczyna się barwą XG.", L"Ayarlardaki XG VST 32 kanala yazıldı. Her parti XG sesiyle başlar."));
	} else if (ok17) {
		m_status.SetWindowText(sel == 1
			? LL14(L"設定の GS VST を全32チャンネルに合わせました。", L"The GS VST from Settings is on all 32 channels.", L"Le VST GS des réglages est sur les 32 canaux.", L"Il VST GS delle impostazioni è sui 32 canali.", L"El VST GS de los ajustes está en los 32 canales.",
				L"설정의 GS VST를 32채널에 맞췄습니다.", L"已把设置里的 GS VST 套到全部 32 通道。", L"VST GS من الإعدادات على كل القنوات الـ32.", L"GS VST из настроек на всех 32 каналах.", L"Das GS-VST aus den Einstellungen liegt auf allen 32 Kanälen.", L"O VST GS das definições está nos 32 canais.", L"De GS-VST uit de instellingen staat op alle 32 kanalen.", L"GS VST z ustawień jest na wszystkich 32 kanałach.", L"Ayarlardaki GS VST 32 kanala yazıldı.")
			: LL14(L"設定の XG VST を全32チャンネルに合わせました。", L"The XG VST from Settings is on all 32 channels.", L"Le VST XG des réglages est sur les 32 canaux.", L"Il VST XG delle impostazioni è sui 32 canali.", L"El VST XG de los ajustes está en los 32 canales.",
				L"설정의 XG VST를 32채널에 맞췄습니다.", L"已把设置里的 XG VST 套到全部 32 通道。", L"VST XG من الإعدادات على كل القنوات الـ32.", L"XG VST из настроек на всех 32 каналах.", L"Das XG-VST aus den Einstellungen liegt auf allen 32 Kanälen.", L"O VST XG das definições está nos 32 canais.", L"De XG-VST uit de instellingen staat op alle 32 kanalen.", L"XG VST z ustawień jest na wszystkich 32 kanałach.", L"Ayarlardaki XG VST 32 kanala yazıldı."));
	} else {
		m_status.SetWindowText(LL14(L"1–16 は合わせました。17–32 の読み込みに失敗しました。", L"Channels 1–16 are set. 17–32 failed to load.", L"Canaux 1–16 prêts. 17–32 en échec.", L"Canali 1–16 ok. 17–32 non caricati.", L"Canales 1–16 listos. 17–32 no cargaron.",
			L"1–16은 맞췄습니다. 17–32 읽기 실패.", L"1–16 已套上。17–32 加载失败。", L"1–16 جاهزة. فشل 17–32.", L"1–16 готовы. 17–32 не загрузились.", L"1–16 gesetzt. 17–32 fehlgeschlagen.", L"1–16 prontos. 17–32 falhou.", L"1–16 gezet. 17–32 mislukt.", L"1–16 ustawione. 17–32 nie wczytane.", L"1–16 yazıldı. 17–32 yüklenemedi."));
	}
	Invalidate(FALSE);
	return 1;
}

void CSasamiMidiScoreDlg::OnCbnScoreOut()
{
	if (m_outBusy) return;
	int sel = m_out.GetCurSel();
	if (sel < 0) sel = 0;
	if (sel == m_outSel) return;
	/* 未接続から別の音源へ。既にパートへ入っていれば、リセットしてよいか先に聞く。 */
	if (m_outSel == 0 && sel != 0 && ScoreOutHasAssign()) {
		const int yes = AfxMessageBox(LL14(
			L"既に音源が設定されています。切り替えるとリセットされます。よろしいですか？",
			L"An output is already set. Switching will reset it. Continue?",
			L"Une sortie est déjà réglée. Changer la réinitialise. Continuer ?",
			L"Un'uscita è già impostata. Il cambio la azzera. Continuare?",
			L"Ya hay una salida. Cambiar la reinicia. ¿Continuar?",
			L"이미 음원이 설정되어 있습니다. 바꾸면 초기화됩니다. 계속할까요?",
			L"已经设置了音源。切换会重置。要继续吗？",
			L"الخرج مضبوط بالفعل. التبديل يعيد ضبطه. هل تتابع؟",
			L"Выход уже задан. Смена сбросит его. Продолжить?",
			L"Ein Ausgang ist schon gesetzt. Wechsel setzt ihn zurück. Fortfahren?",
			L"Já há uma saída. Trocar redefine. Continuar?",
			L"Er is al een uitgang. Wisselen reset die. Doorgaan?",
			L"Wyjście jest już ustawione. Zmiana je zresetuje. Kontynuować?",
			L"Zaten bir çıkış var. Değiştirmek sıfırlar. Devam edilsin mi?"),
			MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
		if (yes != IDYES) {
			m_outBusy = 1;
			m_out.SetCurSel(m_outSel);
			m_outBusy = 0;
			return;
		}
	}
	if (!ApplyScoreOut(sel)) {
		m_outBusy = 1;
		m_out.SetCurSel(m_outSel);
		m_outBusy = 0;
		return;
	}
	m_outSel = sel;
}

static int s_gsMapBusy;

static int ScChIsDrum(const ScMidiDoc* d, int ch)
{
	if (!d || !d->ev) return ScMidiPartDefaultDrum(ch);
	return ScMidiPartIsDrum(d->ev, d->evCount, ch, 0);
}

/* メロディのキャピタルだけ。ch9 とドラム印、MSB 127（LA）は触らない。 */
static void ScApplyGsMapBanks(ScMidiDoc* d, int map)
{
	if (!d || !d->ev || map < 1 || map > 5) return;
	const int lsb = (map == 5) ? 0 : map;
	for (int i = 0; i < d->evCount; i++) {
		if (d->ev[i].kind != SC_EV_BANK) continue;
		if (ScChIsDrum(d, (int)d->ev[i].ch)) continue;
		if (d->ev[i].a == 127) continue;
		if (d->ev[i].a != 0) continue;
		const int old = (int)d->ev[i].b;
		if (old == 0 || (old >= 1 && old <= 4))
			d->ev[i].b = (uint8_t)lsb;
	}
}

static int ScGsMapFromPeek(const VstMidiListPeek* p)
{
	if (!p) return 0;
	if (p->sysMode == 2 || p->mapKind == 7) return 5;
	if (p->mapKind >= 1 && p->mapKind <= 4) return p->mapKind;
	return 0;
}

void CSasamiMidiScoreDlg::OnCbnGsMap()
{
	if (s_gsMapBusy) return;
	int sel = m_gsMap.GetCurSel();
	if (sel < 0 || sel > 5) sel = 0;
	if (sel == m_doc.gsMap) return;
	m_doc.gsMap = sel;
	if (sel >= 1)
		ScApplyGsMapBanks(&m_doc, sel);
	RefreshProgLabels();
	PushDocToText();
	PersistSession();
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::OnCbnSnap()
{
	const int s = m_snap.GetCurSel();
	if (s >= 0) m_ui.snapFit = (s == 0) ? 1 : 0;
	InvalidateRect(m_gridRc, FALSE);
	UpdateInfoBar();
}

void CSasamiMidiScoreDlg::OnCbnZoom()
{
	const int s = m_zoom.GetCurSel();
	static const int kPx[] = { 14, 21, 28, 42, 56, 84, SC_PX_BEAT_MAX };
	static const int kSc[] = { 70, 85, 100, 130, 160, 200, SC_STAFF_SCALE_MAX };
	int i = s;
	if (i < 0) i = 2;
	if (i > 6) i = 6;
	m_ui.pxBeat = kPx[i];
	m_ui.staffScale = kSc[i];
	PersistUiGeom();
	UpdateScrollBars();
	InvalidateRect(m_bodyRc, FALSE);
	UpdateInfoBar();
}

void CSasamiMidiScoreDlg::JumpToTick(uint32_t tick)
{
	m_ui.markerTick = tick;
	m_ui.playheadTick = tick;
	ScStaffScrollTickIntoView(&m_ui, m_doc.ev, m_doc.evCount, tick, m_gridRc.Width());
	UpdateScrollBars();
	UpdateInfoBar();
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::JumpToBarNumber(int bar1)
{
	if (bar1 < 1) bar1 = 1;
	const int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	JumpToTick(ScStaffTickFromBar(m_doc.ev, m_doc.evCount, bar1, mn, md));
}

void CSasamiMidiScoreDlg::JumpBar(int deltaBars)
{
	const int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	int bar = 1, beat = 1, rem = 0;
	ScStaffBarBeatFromTick(m_doc.ev, m_doc.evCount, m_ui.markerTick, mn, md, &bar, &beat, &rem);
	bar += deltaBars;
	if (bar < 1) bar = 1;
	JumpToBarNumber(bar);
}

void CSasamiMidiScoreDlg::SwitchPart(int delta)
{
	int ch = m_curCh;
	for (int n = 0; n < m_ui.trackCount; n++) {
		ch += delta;
		if (ch < 0) ch = m_ui.trackCount - 1;
		if (ch >= m_ui.trackCount) ch = 0;
		if (m_ui.visible[ch]) break;
	}
	if (ch == m_curCh) return;
	m_curCh = ch;
	if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
	m_ui.markerSolidTrack = m_curCh;
	ScStaffLoadPartStrip(&m_ui, m_curCh);
	SyncStripCombos();
	RefreshStrip();
	UpdateHelpBar();
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::ToggleMuteCur()
{
	if (m_curCh < 0 || m_curCh >= 32) return;
	m_ui.mute[m_curCh] ^= 1;
	ApplyMuteSoloToLive();
	InvalidateRect(m_trackRc, FALSE);
	UpdateInfoBar();
}

void CSasamiMidiScoreDlg::ToggleSoloCur()
{
	if (m_curCh < 0 || m_curCh >= 32) return;
	m_ui.solo[m_curCh] ^= 1;
	ApplyMuteSoloToLive();
	InvalidateRect(m_trackRc, FALSE);
	UpdateInfoBar();
}

void CSasamiMidiScoreDlg::OnBnClickedRangePlay() { PreviewRangeInstant(); }
void CSasamiMidiScoreDlg::OnBnClickedBarPrev() { JumpBar(-1); }
void CSasamiMidiScoreDlg::OnBnClickedBarNext() { JumpBar(1); }
void CSasamiMidiScoreDlg::OnBnClickedBarGo()
{
	CString s; if (m_edBar.GetSafeHwnd()) m_edBar.GetWindowText(s);
	int bar = _wtoi(s);
	if (bar < 1) {
		const int mn = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
		const int md = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
		int cur = 1;
		ScStaffBarBeatFromTick(m_doc.ev, m_doc.evCount, m_ui.markerTick, mn, md, &cur, NULL, NULL);
		if (CSasamiSimpleInputDlg::AskNumber(this,
			LL14(L"小節へ移動", L"Go to bar", L"Aller à la mesure", L"Vai alla battuta", L"Ir al compás",
				L"마디로 이동", L"跳到小节", L"الانتقال إلى المازورة", L"Перейти к такту", L"Zum Takt", L"Ir ao compasso", L"Ga naar maat", L"Idź do taktu", L"Ölçüye git"),
			LL14(L"小節番号 (1–)", L"Bar number (1–)", L"Numéro de mesure (1–)", L"Numero battuta (1–)", L"Número de compás (1–)",
				L"마디 번호 (1–)", L"小节号 (1–)", L"رقم المازورة (1–)", L"Номер такта (1–)", L"Taktnummer (1–)", L"Número do compasso (1–)", L"Maatnummer (1–)", L"Numer taktu (1–)", L"Ölçü numarası (1–)"),
			cur, 1, 9999, &bar) != IDOK)
			return;
	}
	JumpToBarNumber(bar);
}
void CSasamiMidiScoreDlg::OnBnClickedMute() { ToggleMuteCur(); }
void CSasamiMidiScoreDlg::OnBnClickedSolo() { ToggleSoloCur(); }
void CSasamiMidiScoreDlg::OnBnClickedMore()
{
	m_chromeDetail = m_chromeDetail ? 0 : 1;
	ApplyLang();
	LayoutChrome();
}

void CSasamiMidiScoreDlg::RefreshChComboLabels()
{
	if (!m_ch.GetSafeHwnd()) return;
	const int keep = m_ch.GetCurSel();
	m_ch.ResetContent();
	for (int i = 0; i < SC_MIDI_CH; i++) {
		wchar_t s[48];
		const int drum = ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, i, 0);
		const int slot = ScMidiPartDrumSlot(m_doc.ev, m_doc.evCount, i, 0);
		if (drum)
			_snwprintf_s(s, _TRUNCATE, L"Ch %d  D%d", i + 1, slot ? 2 : 1);
		else
			_snwprintf_s(s, _TRUNCATE, L"Ch %d", i + 1);
		m_ch.AddString(s);
	}
	m_ch.SetCurSel(keep >= 0 ? keep : m_curCh);
}

void CSasamiMidiScoreDlg::OnBnClickedPal()
{
	CRect r;
	m_btnPal.GetWindowRect(&r);
	CSasamiNotePaletteDlg::OpenNear(this, CPoint(r.left, r.bottom + 4));
}

LRESULT CSasamiMidiScoreDlg::OnPalDur(WPARAM w, LPARAM l)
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
		case SASAMI_PAL_CMD_FIT: {
			m_ui.snapFit ^= 1;
			CString s;
			s.Format(L"Grid fit %s", m_ui.snapFit ? L"ON" : L"OFF");
			m_status.SetWindowText(s);
			InvalidateRect(m_gridRc, FALSE);
			return 0;
		}
		case SASAMI_PAL_CMD_TEMPO:
			m_ui.tool = SC_TOOL_TEMPO;
			UpdateNoteCursor();
			m_status.SetWindowText(LL14(L"テンポツール — 五線をクリック", L"Tempo tool — click staff", L"Outil tempo — clic portée", L"Strumento tempo — clic pentagramma", L"Herramienta tempo — clic pentagrama", L"템포 도구 — 보표 클릭", L"速度工具 — 点击五线", L"أداة الإيقاع — انقر المدرج", L"Инструмент темпа — клик по стану", L"Tempo-Werkzeug — Notensystem klicken", L"Ferramenta de tempo — clique na pauta", L"Tempo-gereedschap — klik notenbalk", L"Narzędzie tempa — kliknij pięciolinię", L"Tempo aracı — portede tıkla"));
			return 0;
		case SASAMI_PAL_CMD_GT:
			m_edGt.SetFocus();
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
			m_status.SetWindowText(LL14(L"タイツール", L"Tie tool", L"Outil liaison", L"Strumento legatura", L"Herramienta ligadura", L"타이 도구", L"连音工具", L"أداة الربط", L"Инструмент лиги", L"Bindebogen-Werkzeug", L"Ferramenta de ligadura", L"Boog-gereedschap", L"Narzędzie legato", L"Bağ aracı"));
			return 0;
		case SASAMI_PAL_CMD_LOOP_START:
		case SASAMI_PAL_CMD_LOOP_END:
		case SASAMI_PAL_CMD_PED_ON:
		case SASAMI_PAL_CMD_PED_OFF: {
			/* Palette is a separate window — hover stays stale. Insert at red bar.
			   Eraser tool + palette mark = delete that mark kind at the red bar. */
			const int ch = m_curCh;
			uint32_t atTick = m_ui.markerTick;
			if (m_ui.tool == SC_TOOL_ERASER) {
				uint8_t kind = SC_EV_FM_LOOP_START;
				if (cmdId == SASAMI_PAL_CMD_LOOP_END) kind = SC_EV_FM_LOOP_END;
				else if (cmdId == SASAMI_PAL_CMD_PED_ON) kind = SC_EV_PEDAL_ON;
				else if (cmdId == SASAMI_PAL_CMD_PED_OFF) kind = SC_EV_PEDAL_OFF;
				const int n = ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, kind);
				if (n > 0) {
					RefreshStrip();
					PushDocToText();
					InvalidateRect(m_bodyRc, FALSE);
					CString st;
					st.Format(L"Deleted %d mark(s) at red bar (MIDI %d)", n, ch + 1);
					m_status.SetWindowText(st);
				} else {
					m_status.SetWindowText(LL14(L"赤バー位置にその種類のマークはありません — マーカーを動かすか消しゴムで記号をクリック", L"No mark of that kind at red bar — move marker or click the glyph with Eraser", L"Pas de marque de ce type à la barre rouge — déplacez le marqueur ou cliquez le glyphe avec la Gomme", L"Nessun segno di quel tipo sulla barra rossa — sposta il marcatore o clicca il glifo con la Gomma", L"No hay marca de ese tipo en la barra roja — mueve el marcador o haz clic en el glifo con Borrar", L"빨간 바에 해당 종류 마크 없음 — 마커를 옮기거나 지우개로 기호 클릭", L"红条处无该类型标记 — 移动标记或用橡皮点击符号", L"لا علامة من هذا النوع عند الشريط الأحمر — حرّك العلامة أو انقر الرمز بالممحاة", L"Нет такого знака на красной метке — сдвиньте маркер или кликните глиф ластиком", L"Kein solches Zeichen an roter Markierung — Markierung verschieben oder Glyphe mit Radierer klicken", L"Sem marca desse tipo na barra vermelha — mova o marcador ou clique no glifo com a borracha", L"Geen markering van dat type op rode balk — verplaats markering of klik glyph met gum", L"Brak takiego znaku na czerwonym pasku — przesuń znacznik lub kliknij glif gumką", L"Kırmızı çubukta o tür işaret yok — işareti taşı veya silgiyle glife tıkla"));
				}
				return 0;
			}
			int ok = 0;
			uint8_t placedKind = SC_EV_FM_LOOP_START;
			if (cmdId == SASAMI_PAL_CMD_LOOP_START) {
				placedKind = SC_EV_FM_LOOP_START;
				/* Toggle-off: no need to ask count again. */
				if (!m_ui.markStack
					&& ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)ch, SC_EV_FM_LOOP_START)) {
					ok = ScMidiAddLoopStart(&m_doc, atTick, ch, 2, 0);
				} else {
					int n = 2;
					if (CSasamiSimpleInputDlg::AskNumber(this, L"ループ開始 |:",
						L"繰り返し回数 (1–99)", 2, 1, 99, &n) != IDOK)
						return 0;
					ok = ScMidiAddLoopStart(&m_doc, atTick, ch, n, m_ui.markStack);
				}
			} else if (cmdId == SASAMI_PAL_CMD_LOOP_END) {
				placedKind = SC_EV_FM_LOOP_END;
				ok = ScMidiAddLoopEnd(&m_doc, atTick, ch, m_ui.markStack);
			} else if (cmdId == SASAMI_PAL_CMD_PED_ON) {
				placedKind = SC_EV_PEDAL_ON;
				ok = ScMidiAddPedalOn(&m_doc, atTick, ch, m_ui.markStack);
			} else {
				placedKind = SC_EV_PEDAL_OFF;
				ok = ScMidiAddPedalOff(&m_doc, atTick, ch, m_ui.markStack);
			}
			if (ok) {
				m_ui.visible[ch] = 1;
				RefreshStrip();
				PushDocToText();
				InvalidateRect(m_bodyRc, FALSE);
				CString st;
				const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)ch, placedKind);
				if (!m_ui.markStack && !still)
					st.Format(L"MIDI %d mark removed @ %u", ch + 1, (unsigned)atTick);
				else
					st.Format(L"MIDI %d mark @ %u (red bar)", ch + 1, (unsigned)atTick);
				m_status.SetWindowText(st);
			}
			return 0;
		}
		case SASAMI_PAL_CMD_OTTAVA_8VA:
		case SASAMI_PAL_CMD_OTTAVA_8VB:
		case SASAMI_PAL_CMD_OTTAVA_16VA:
		case SASAMI_PAL_CMD_OTTAVA_16VB:
		case SASAMI_PAL_CMD_OTTAVA_32VA:
		case SASAMI_PAL_CMD_OTTAVA_32VB:
		case SASAMI_PAL_CMD_OTTAVA_LOCO: {
			const int ch = m_curCh;
			uint32_t atTick = m_ui.markerTick;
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
				const uint8_t kind = (oct == 0) ? SC_EV_OTTAVA_END : SC_EV_OTTAVA;
				int n = ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, kind);
				if (oct != 0)
					n += ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, SC_EV_OTTAVA_END);
				else
					n += ScDeleteMarksAt(m_doc.ev, &m_doc.evCount, atTick, ch, SC_EV_OTTAVA);
				if (n > 0) {
					RefreshStrip();
					PushDocToText();
					InvalidateRect(m_bodyRc, FALSE);
					m_status.SetWindowText(LL14(L"赤バー位置のオッターバ/loco を削除しました", L"Deleted ottava/loco at red bar", L"Ottava/loco supprimé à la barre rouge", L"Ottava/loco eliminato sulla barra rossa", L"Ottava/loco borrado en la barra roja", L"빨간 바의 옥타바/loco 삭제", L"已删除红条处的八度/loco", L"تم حذف ottava/loco عند الشريط الأحمر", L"Удалены ottava/loco на красной метке", L"Ottava/loco an roter Markierung gelöscht", L"Ottava/loco apagado na barra vermelha", L"Ottava/loco op rode balk verwijderd", L"Usunięto ottava/loco na czerwonym pasku", L"Kırmızı çubuktaki ottava/loco silindi"));
				} else {
					m_status.SetWindowText(LL14(L"赤バー位置にオッターバはありません — 消しゴム+譜表ラベルクリックも可", L"No ottava at red bar — Eraser+click staff label also works", L"Pas d’ottava à la barre rouge — Gomme+clic sur l’étiquette de portée aussi", L"Nessuna ottava sulla barra rossa — Gomma+clic sull’etichetta del rigo anche", L"No hay ottava en la barra roja — Borrar+clic en la etiqueta del pentagrama también", L"빨간 바에 옥타바 없음 — 지우개+보표 라벨 클릭도 가능", L"红条处无八度 — 橡皮+点击谱表标签也可", L"لا ottava عند الشريط الأحمر — الممحاة+النقر على تسمية المدرج أيضًا", L"Нет ottava на красной метке — ластик+клик по метке нотоносца тоже", L"Keine Ottava an roter Markierung — Radierer+Klick auf Notenzeilen-Label auch", L"Sem ottava na barra vermelha — borracha+clique no rótulo da pauta também", L"Geen ottava op rode balk — gum+klik op notenbalklabel ook", L"Brak ottavy na czerwonym pasku — gumka+klik etykiety pięciolinii też", L"Kırmızı çubukta ottava yok — silgi+porte etiketi tıklama da çalışır"));
				}
				return 0;
			}
			int ok = (oct == 0)
				? ScMidiAddOttavaEnd(&m_doc, atTick, ch, m_ui.markStack)
				: ScMidiAddOttava(&m_doc, atTick, ch, oct, m_ui.markStack);
			if (ok) {
				m_ui.visible[ch] = 1;
				ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
				RefreshStrip();
				PushDocToText();
				InvalidateRect(m_bodyRc, FALSE);
				CString st;
				const uint8_t kind = (oct == 0) ? SC_EV_OTTAVA_END : SC_EV_OTTAVA;
				const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)ch, kind);
				if (!m_ui.markStack && !still)
					st.Format(L"MIDI %d %s removed @ %u", ch + 1, ScStaffOttavaLabel(oct), (unsigned)atTick);
				else
					st.Format(L"MIDI %d %s @ red bar tick %u", ch + 1, ScStaffOttavaLabel(oct), (unsigned)atTick);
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
					L"FX place à la barre rouge", L"FX sulla barra rossa", L"FX en barra roja",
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
	/* wParam is authoritative final ticks from palette (guards recompute mismatch). */
	if ((int)w > 0) m_ui.placeDur = (int)w;
	if (m_ui.placeDur < 1) m_ui.placeDur = 1;
	if (m_placeRest) m_ui.helpTopic = SC_HELP_REST;
	else if (m_accidental != 0) m_ui.helpTopic = SC_HELP_ACCIDENTAL;
	else if (m_ui.tuplet) m_ui.helpTopic = SC_HELP_TUPLET;
	else m_ui.helpTopic = SC_HELP_PAL_NOTE;
	UpdateNoteCursor();
	UpdateHelpBar();
	CString s;
	s.Format(L"Dur=%d%s%s%s%s Fit%s",
		m_ui.placeDur,
		m_placeRest ? L" rest" : L"",
		m_ui.dotted ? L" dot" : L"",
		m_ui.tuplet ? L" tup" : L"",
		m_accidental > 0 ? L" #" : (m_accidental < 0 ? L" b" : L""),
		m_ui.snapFit ? L"ON" : L"OFF");
	if (m_ui.tuplet) {
		CString t;
		t.Format(L"%d", m_ui.tuplet);
		s += L" ";
		s += t;
	}
	m_status.SetWindowText(s);
	InvalidateRect(m_gridRc, FALSE);
	return 0;
}

void CSasamiMidiScoreDlg::OnBnClickedPropUpd()
{
	if (m_propMode == 1) {
		ApplyProgPropToCh();
		return;
	}
	CString sn, sg, sv;
	m_edNote.GetWindowText(sn);
	m_edGt.GetWindowText(sg);
	m_edVel.GetWindowText(sv);
	int note = _wtoi(sn);
	int gate = _wtoi(sg);
	int vel = _wtoi(sv);
	if (gate < 1) gate = 1;
	if (gate > 100) gate = 100;
	if (vel < 1) vel = 1;
	if (vel > 127) vel = 127;
	if (m_ui.nSel > 1 || (m_ui.nSel == 1 && m_ui.selEv < 0)) {
		HistPush();
		ScBulkPropsSelected(m_doc.ev, m_doc.evCount, &m_ui, vel, gate, 1, 1);
		InvalidateRect(m_gridRc, FALSE);
		m_status.SetWindowText(LL14(L"選択にVel/Gateを一括適用", L"Bulk Vel/Gate applied to selection", L"Vel/Gate appliqués à la sélection", L"Vel/Gate applicati alla selezione", L"Vel/Gate aplicados a la selección",
			L"선택에 Vel/Gate 일괄 적용", L"已对选区批量应用Vel/Gate", L"تطبيق Vel/Gate على التحديد", L"Vel/Gate применены к выделению", L"Vel/Gate auf Auswahl angewendet", L"Vel/Gate aplicados à seleção", L"Vel/Gate toegepast op selectie", L"Vel/Gate zastosowane do zaznaczenia", L"Vel/Gate seçime uygulandı"));
		return;
	}
	if (m_ui.selEv < 0 || m_ui.selEv >= m_doc.evCount) return;
	ScEvent& e = m_doc.ev[m_ui.selEv];
	if (e.kind != SC_EV_NOTE) return;
	HistPush();
	if (note < 0) note = 0;
	if (note > 127) note = 127;
	e.a = (uint8_t)note;
	e.b = (uint8_t)vel;
	e.c = (uint8_t)gate;
	InvalidateRect(m_gridRc, FALSE);
}

void CSasamiMidiScoreDlg::OnBnClickedTempo()
{
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, ScStaffBpmFromTempoT(m_doc.tempoT));
	const int colMax = ScStaffStripColCount(&m_ui);
	int col = ScStaffStripTickToCol(&m_ui, m_ui.markerTick);
	if (col < 0) col = 0;
	if (col >= colMax) col = colMax - 1;
	int bpm = (int)m_ui.globalTempoStrip[col];
	if (bpm < 40) bpm = ScStaffBpmFromTempoT(m_doc.tempoT);
	if (CSasamiSimpleInputDlg::AskNumber(this, LL14(L"テンポ", L"Tempo", L"Tempo", L"Tempo", L"Tempo",
			L"템포", L"速度", L"إيقاع", L"Темп", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"Tempo"),
		LL14(L"赤マーカー位置から次の変化点まで BPM (40–300)", L"BPM at marker through next change (40–300)",
			L"BPM au marqueur", L"BPM al marcatore", L"BPM en marcador", L"BPM (40–300)", L"BPM (40–300)",
			L"BPM", L"BPM", L"BPM", L"BPM", L"BPM", L"BPM", L"BPM"),
		bpm, 40, 300, &bpm) != IDOK)
		return;
	ScStaffApplyTempoAtMarker(&m_doc, &m_ui, m_doc.ev, m_doc.evCount, m_ui.markerTick, bpm);
	PushDocToText();
	CString s;
	const int colEnd = ScStaffBandSegmentEndCol(m_ui.globalTempoStrip, colMax, col);
	s.Format(LL14(L"マーカー tick=%u: BPM %d を col %d–%d に設定", L"Marker tick=%u: BPM %d set cols %d–%d",
		L"Marqueur tick=%u: BPM %d cols %d–%d", L"Marcatore tick=%u: BPM %d col %d–%d", L"Marcador tick=%u: BPM %d col %d–%d",
		L"마커 tick=%u: BPM %d col %d–%d", L"标记 tick=%u: BPM %d col %d–%d", L"tick=%u BPM %d", L"tick=%u BPM %d col %d–%d",
		L"Marker tick=%u: BPM %d Spalten %d–%d", L"Marcador tick=%u: BPM %d", L"Marker tick=%u: BPM %d", L"Znacznik tick=%u: BPM %d col %d–%d", L"Isaret tick=%u: BPM %d col %d–%d"),
		(unsigned)m_ui.markerTick, bpm, col, colEnd);
	m_status.SetWindowText(s);
	InvalidateRect(m_gridRc, FALSE);
}

int CSasamiMidiScoreDlg::BuildToTemp(wchar_t* outPath, int outCch, uint32_t fromTick, uint32_t toTick)
{
	SyncVstBindsFromLive();
	int anySolo = 0;
	for (int i = 0; i < m_ui.trackCount; i++) if (m_ui.solo[i]) { anySolo = 1; break; }
	ScMidiDoc* tmp = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), 0, sizeof(ScMidiDoc));
	if (!tmp) return 0;
	*tmp = m_doc;
	int w = 0;
	for (int i = 0; i < tmp->evCount; i++) {
		int ch = tmp->ev[i].ch;
		const int kind = tmp->ev[i].kind;
		const int global = (kind == SC_EV_TEMPO || kind == SC_EV_METER || kind == SC_EV_SYSEX);
		if (!global) {
			if (ch < 0 || ch >= m_ui.trackCount) continue;
			if (m_ui.mute[ch]) continue;
			if (anySolo && !m_ui.solo[ch]) continue;
		}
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
	/* 終端 tick 指定(その場再生の範囲切り出し)。fromTick ぶんシフト済みの相対 tick で
	   窓長 winLen より後に始まるイベントを落とす。引き継ぎ設定(tick0)と窓内開始の音符は残す
	   (音符は窓を越えて鳴り切ってよい＝自然)。 */
	if (toTick > fromTick && tmp->evCount > 0) {
		const uint32_t winLen = toTick - fromTick;
		int w2 = 0;
		for (int i = 0; i < tmp->evCount; i++) {
			if (tmp->ev[i].tick < winLen) tmp->ev[w2++] = tmp->ev[i];
		}
		tmp->evCount = w2;
	}

	/* Do NOT VstLiveCaptureStates here — pipe GET_STATE while Host32 is busy
	   (SampleTank soft-hide / multi-load) crashes on 再生確認/保存. States must
	   already be in m_doc.bind from editor-close snap. */

	SasamiWriteMidi* wr = (SasamiWriteMidi*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SasamiWriteMidi));
	if (!wr) { HeapFree(GetProcessHeap(), 0, tmp); return 0; }
	if (!ScMidiDocToWrite(tmp, wr)) {
		HeapFree(GetProcessHeap(), 0, wr);
		HeapFree(GetProcessHeap(), 0, tmp);
		const wchar_t* why = ScGetLastWriteErr();
		m_status.SetWindowText(why && why[0] ? why : L"Build failed");
		return 0;
	}
	HeapFree(GetProcessHeap(), 0, tmp);
	/* Any VST path forces .mpsmv trailer so preview/host load HALion etc. */
	for (int i = 0; i < 32; i++) {
		if (m_doc.bind.vstPath[i][0]) {
			wr->isMpw3 = 1;
			wcsncpy_s(wr->vstPath[i], m_doc.bind.vstPath[i], _TRUNCATE);
			wr->vstProg[i] = m_doc.bind.vstProg[i];
			wr->vstBankMsb[i] = m_doc.bind.vstBankMsb[i];
			wr->vstBankLsb[i] = m_doc.bind.vstBankLsb[i];
			wr->vstForceCh[i] = m_doc.bind.vstForceCh[i];
			if (m_doc.bind.vstCompLen[i] && m_doc.bind.vstComp[i])
				SasamiVstBlobSet(&wr->vstComp[i], &wr->vstCompLen[i],
					m_doc.bind.vstComp[i], m_doc.bind.vstCompLen[i]);
			if (m_doc.bind.vstCtrlLen[i] && m_doc.bind.vstCtrl[i])
				SasamiVstBlobSet(&wr->vstCtrl[i], &wr->vstCtrlLen[i],
					m_doc.bind.vstCtrl[i], m_doc.bind.vstCtrlLen[i]);
		}
	}
	if (m_doc.bind.isMpw3) wr->isMpw3 = 1;
	uint8_t* bin = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, SASAMI_WRITE_MAX);
	if (!bin) { SasamiWriteMidiClear(wr); HeapFree(GetProcessHeap(), 0, wr); return 0; }
	uint32_t sz = 0;
	if (wr->isMpw3)
		sz = SasamiBuildMpw3(wr, bin, SASAMI_WRITE_MAX);
	else
		sz = SasamiBuildMpw2(wr, bin, SASAMI_WRITE_MAX);
	const int outMpsmv = wr->isMpw3 ? 1 : 0;
	SasamiWriteMidiClear(wr); HeapFree(GetProcessHeap(), 0, wr);
	if (!sz) {
		HeapFree(GetProcessHeap(), 0, bin);
		m_status.SetWindowText(LL14(L"出力サイズが0です", L"Output size 0", L"Taille de sortie 0", L"Dimensione output 0", L"Tamaño de salida 0", L"출력 크기 0", L"输出大小为0", L"حجم الإخراج 0", L"Размер вывода 0", L"Ausgabegröße 0", L"Tamanho de saída 0", L"Uitvoergrootte 0", L"Rozmiar wyjścia 0", L"Çıkış boyutu 0"));
		return 0;
	}
	wchar_t dir[MAX_PATH];
	GetTempPathW(MAX_PATH, dir);
	_snwprintf_s(outPath, outCch, _TRUNCATE, L"%sogg_sasami_score.%s", dir, outMpsmv ? L"mpsmv" : L"mpw2");
	if (!SasamiWriteFileW(outPath, bin, sz)) {
		HeapFree(GetProcessHeap(), 0, bin);
		m_status.SetWindowText(LL14(L"書き込みに失敗しました", L"Write failed", L"Échec écriture", L"Scrittura non riuscita", L"Error al escribir", L"쓰기 실패", L"写入失败", L"فشل الكتابة", L"Ошибка записи", L"Schreiben fehlgeschlagen", L"Falha ao gravar", L"Schrijven mislukt", L"Zapis nieudany", L"Yazma başarısız"));
		return 0;
	}
	wcsncpy_s(m_lastOut, outPath, _TRUNCATE);
	HeapFree(GetProcessHeap(), 0, bin);
	/* Sidecar .mid next to temp so ResolvePlayPath can fall back if convert fails. */
	{
		wchar_t midTmp[MAX_PATH]; midTmp[0] = 0;
		if (SasamiConvertPathToMidiFile(outPath, midTmp, MAX_PATH) && midTmp[0]) {
			wchar_t side[MAX_PATH];
			wcsncpy_s(side, outPath, _TRUNCATE);
			wchar_t* d = wcsrchr(side, L'.');
			if (d) {
				wcscpy_s(d, MAX_PATH - (int)(d - side), L".mid");
				CopyFileW(midTmp, side, FALSE);
			}
		}
	}
	CString ok;
	ok.Format(L"OK %u bytes -> %s", sz, outPath);
	m_status.SetWindowText(ok);
	return 1;
}

void CSasamiMidiScoreDlg::OnBnClickedSave()
{
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH)) return;
	int mpw3 = ScMidiDocNeedsMpsmv(&m_doc) ? 1 : 0;
	CFileDialog dlg(FALSE, mpw3 ? L"mpsmv" : L"mpw2",
		mpw3 ? L"song.mpsmv" : L"song.mpw2",
		OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
		L"MPSMV/MPW2 (*.mpsmv;*.mpw2)|*.mpsmv;*.mpw2|MPY (*.mpy)|*.mpy||", this);
	if (dlg.DoModal() != IDOK) return;
	CString dest = dlg.GetPathName();
	if (dest.Right(4).CompareNoCase(L".mpy") == 0) {
		SasamiWriteMidi* wr = (SasamiWriteMidi*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SasamiWriteMidi));
		if (!wr) return;
		if (!ScMidiDocToWrite(&m_doc, wr)) { HeapFree(GetProcessHeap(), 0, wr); return; }
		uint8_t* bin = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, SASAMI_WRITE_MAX);
		if (!bin) { SasamiWriteMidiClear(wr); HeapFree(GetProcessHeap(), 0, wr); return; }
		uint32_t sz = SasamiBuildMpy(wr, bin, SASAMI_WRITE_MAX);
		if (sz) SasamiWriteFileW(dest, bin, sz);
		HeapFree(GetProcessHeap(), 0, bin);
		SasamiWriteMidiClear(wr); HeapFree(GetProcessHeap(), 0, wr);
	} else {
		CopyFileW(path, dest, FALSE);
	}
	m_status.SetWindowText(dest);
	PersistSession();
	PushDocToText();
}

void CSasamiMidiScoreDlg::OnBnClickedNew()
{
	NewDocument();
}

void CSasamiMidiScoreDlg::RefreshPartEnabled()
{
	ScStaffRefreshPartEnabled(&m_ui, &m_doc, NULL, m_doc.ev, m_doc.evCount, savedata.sasamiMidiPartMask);
	if (m_btnShowAll.GetSafeHwnd())
		m_btnShowAll.SetWindowText(m_ui.showCh32 ? L"16ch" : L"32ch");
	UpdateScrollBars();
}

void CSasamiMidiScoreDlg::SyncMeterFromDoc()
{
	ScStaffSetMeter(&m_ui, m_doc.numer > 0 ? m_doc.numer : 4, m_doc.denom > 0 ? m_doc.denom : 4);
}

void CSasamiMidiScoreDlg::LoadFromDoc(const ScMidiDoc& src, int applyFx)
{
	/* Deep-copy bind heaps — operator= would alias malloc'd state blobs. */
	ScMidiVstBindFreeStates(&m_doc.bind);
	ScMidiFxBindFreeStates(&m_doc.fxBind);
	m_doc = src;
	memset(&m_doc.bind.vstComp, 0, sizeof(m_doc.bind.vstComp));
	memset(&m_doc.bind.vstCtrl, 0, sizeof(m_doc.bind.vstCtrl));
	memset(&m_doc.bind.vstCompLen, 0, sizeof(m_doc.bind.vstCompLen));
	memset(&m_doc.bind.vstCtrlLen, 0, sizeof(m_doc.bind.vstCtrlLen));
	memset(&m_doc.fxBind.fxState, 0, sizeof(m_doc.fxBind.fxState));
	memset(&m_doc.fxBind.fxStateLen, 0, sizeof(m_doc.fxBind.fxStateLen));
	for (int i = 0; i < 32; i++) {
		if (src.bind.vstCompLen[i] && src.bind.vstComp[i])
			SasamiVstBlobSet(&m_doc.bind.vstComp[i], &m_doc.bind.vstCompLen[i],
				src.bind.vstComp[i], src.bind.vstCompLen[i]);
		if (src.bind.vstCtrlLen[i] && src.bind.vstCtrl[i])
			SasamiVstBlobSet(&m_doc.bind.vstCtrl[i], &m_doc.bind.vstCtrlLen[i],
				src.bind.vstCtrl[i], src.bind.vstCtrlLen[i]);
		for (int sl = 0; sl < ScMidiFxBind::SC_FX_SLOTS; ++sl) {
			if (src.fxBind.fxStateLen[i][sl] && src.fxBind.fxState[i][sl])
				SasamiVstBlobSet(&m_doc.fxBind.fxState[i][sl], &m_doc.fxBind.fxStateLen[i][sl],
					src.fxBind.fxState[i][sl], src.fxBind.fxStateLen[i][sl]);
		}
	}
	if (applyFx)
		SyncFxBindsToLive();
	SyncMeterFromDoc();
	ScStaffApplyDocClef(&m_ui, m_doc.ev, m_doc.evCount);
	RefreshProgLabels();
	RefreshPartEnabled();
	ScStaffEnsureStripFromDoc(&m_ui, m_doc.ev, m_doc.evCount, m_curCh);
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, 120);
	if (m_gsMap.GetSafeHwnd()) {
		int g = m_doc.gsMap;
		if (g < 0 || g > 5) g = 0;
		s_gsMapBusy = 1;
		m_gsMap.SetCurSel(g);
		s_gsMapBusy = 0;
	}
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::PushDocToText()
{
	/* No text window → nothing to sync (tone-map OK must not allocate 1MB MML). */
	CSasamiTextDlg* t = CSasamiTextDlg::Instance();
	if (!t || !::IsWindow(t->GetSafeHwnd())) return;
	const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* mml = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)mmlCch * sizeof(wchar_t));
	if (!mml) return;
	if (!ScMidiDocToMml(&m_doc, mml, mmlCch)) {
		HeapFree(GetProcessHeap(), 0, mml);
		return;
	}
	t->SetMmlFromScore(mml);
	HeapFree(GetProcessHeap(), 0, mml);
	RefreshBoundRoll();
}

void CSasamiMidiScoreDlg::PullDocFromText()
{
	CSasamiTextDlg* t = CSasamiTextDlg::Instance();
	if (!t || !::IsWindow(t->GetSafeHwnd())) return;
	/* Unedited score mirror — do not expand→fold back over the live score. */
	if (!t->IsTextDirty()) return;
	CString text = t->GetMmlText();
	if (text.IsEmpty()) return;
	ScMidiDoc* tmp = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
	if (!tmp) return;
	wchar_t err[128];
	int errLine = 0;
	if (!ScCompileMidiMml(text, tmp, &errLine, err, 128)) {
		HeapFree(GetProcessHeap(), 0, tmp);
		m_status.SetWindowText(LL14(L"テキストのコンパイルに失敗 — 譜面は変更しません", L"Text compile failed — score left unchanged", L"Échec compilation texte — partition inchangée", L"Compilazione testo non riuscita — partitura invariata", L"Falló la compilación de texto — partitura sin cambios", L"텍스트 컴파일 실패 — 악보 유지", L"文本编译失败 — 谱面未改", L"فشل تجميع النص — النتيجة دون تغيير", L"Ошибка компиляции текста — партитура без изменений", L"Textkompilierung fehlgeschlagen — Partitur unverändert", L"Falha na compilação do texto — partitura inalterada", L"Tekstcompilatie mislukt — partituur ongewijzigd", L"Kompilacja tekstu nieudana — partytura bez zmian", L"Metin derlemesi başarısız — skor değişmedi"));
		return;
	}
	LoadFromDoc(*tmp);
	/* LoadFromDoc copies events; free bind heaps owned by tmp. */
	ScMidiDocClear(tmp);
	HeapFree(GetProcessHeap(), 0, tmp);
	m_status.SetWindowText(LL14(L"テキストから譜面を同期しました", L"Score synced from text", L"Partition synchronisée depuis le texte", L"Partitura sincronizzata dal testo", L"Partitura sincronizada desde el texto", L"텍스트에서 악보 동기화", L"已从文本同步谱面", L"تمت مزامنة النتيجة من النص", L"Партитура синхронизирована из текста", L"Partitur aus Text synchronisiert", L"Partitura sincronizada do texto", L"Partituur gesynchroniseerd uit tekst", L"Partytura zsynchronizowana z tekstu", L"Skor metinden eşlendi"));
}

void CSasamiMidiScoreDlg::NewDocument()
{
	ScStaffStopHostPreview(&m_ui);
	ScMidiDocClear(&m_doc);
	m_doc.tempoT = 13000;
	m_ui.selEv = -1;
	m_ui.nSel = 0;
	m_ui.playheadTick = 0;
	m_ui.previewActive = 0;
	m_ui.previewEngineSeen = 0;
	m_ui.markerTick = 0;
	m_ui.loopATick = -1;
	m_ui.loopBTick = -1;
	m_ui.markerSeekArmed = 0;
	m_ui.previewOriginTick = 0;
	m_ui.previewWavMode = 0;
	for (int i = 0; i < 32; i++) {
		m_ui.mute[i] = 0;
		m_ui.solo[i] = 0;
		m_ui.vstIsVst3[i] = 0;
		m_ui.vstLabel[i][0] = 0;
		m_ui.progLabel[i][0] = 0;
	}
	if (m_gsMap.GetSafeHwnd()) {
		s_gsMapBusy = 1;
		m_gsMap.SetCurSel(0);
		s_gsMapBusy = 0;
	}
	SyncMeterFromDoc();
	ScStaffApplyDocClef(&m_ui, m_doc.ev, m_doc.evCount);
	RefreshProgLabels();
	RefreshPartEnabled();
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	ScSessionClearLast();
	{
		wchar_t dir[MAX_PATH];
		wchar_t p[MAX_PATH];
		GetTempPathW(MAX_PATH, dir);
		_snwprintf_s(p, _TRUNCATE, L"%sogg_sasami_score.mpsmv", dir);
		SasamiInvalidateTempMidi(p);
		DeleteFileW(p);
		_snwprintf_s(p, _TRUNCATE, L"%sogg_sasami_score.mpw2", dir);
		SasamiInvalidateTempMidi(p);
		DeleteFileW(p);
		_snwprintf_s(p, _TRUNCATE, L"%sogg_sasami_score.mid", dir);
		DeleteFileW(p);
	}
	if (CSasamiTextDlg* t = CSasamiTextDlg::Instance()) {
		if (::IsWindow(t->GetSafeHwnd()))
			t->SetMmlFromScore(L"; SASAMI MML / MML3\r\n@METER 4/4\r\n#1\r\nt120\r\nl4 o4\r\n");
	}
	m_status.SetWindowText(LL14(L"新規ドキュメント", L"New document", L"Nouveau document", L"Nuovo documento", L"Documento nuevo", L"새 문서", L"新建文档", L"مستند جديد", L"Новый документ", L"Neues Dokument", L"Novo documento", L"Nieuw document", L"Nowy dokument", L"Yeni belge"));
	if (m_bodyRc.Width() > 0)
		InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::PersistUiGeom()
{
	ScSaveWndGeom(this, &savedata.sasamiMidiX, &savedata.sasamiMidiY,
		&savedata.sasamiMidiW, &savedata.sasamiMidiH);
	savedata.sasamiMidiPxBeat = m_ui.pxBeat;
	savedata.sasamiMidiStaffScale = m_ui.staffScale;
	savedata.sasamiMidiScrollX = m_ui.scrollX;
	savedata.sasamiMidiScrollY = m_ui.scrollY;
	savedata.sasamiMidiPartMask = ScStaffPackPartMask(&m_ui);
}

void CSasamiMidiScoreDlg::RestoreUiGeom()
{
	if (savedata.sasamiMidiPxBeat >= SC_PX_BEAT_MIN && savedata.sasamiMidiPxBeat <= SC_PX_BEAT_MAX)
		m_ui.pxBeat = savedata.sasamiMidiPxBeat;
	if (savedata.sasamiMidiStaffScale >= SC_STAFF_SCALE_MIN && savedata.sasamiMidiStaffScale <= SC_STAFF_SCALE_MAX)
		m_ui.staffScale = savedata.sasamiMidiStaffScale;
	if (savedata.sasamiMidiScrollX >= 0)
		m_ui.scrollX = savedata.sasamiMidiScrollX;
	if (savedata.sasamiMidiScrollY >= 0)
		m_ui.scrollY = savedata.sasamiMidiScrollY;
	m_ui.markStack = savedata.sasamiMarkStack ? 1 : 0;
	if (!ScRestoreWndGeom(this, savedata.sasamiMidiX, savedata.sasamiMidiY,
		savedata.sasamiMidiW, savedata.sasamiMidiH, 720, 420))
		SetWindowPos(NULL, 0, 0, 1100, 720, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	LayoutChrome();
	UpdateScrollBars();
}

void CSasamiMidiScoreDlg::PersistSession()
{
	PersistUiGeom();
	const int mmlCch = (int)(SC_TEXT_MAX / sizeof(wchar_t));
	wchar_t* mml = (wchar_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
		(SIZE_T)mmlCch * sizeof(wchar_t));
	if (!mml) return;
	if (CSasamiTextDlg* t = CSasamiTextDlg::Instance()) {
		if (::IsWindow(t->GetSafeHwnd())) {
			CString s = t->GetMmlText();
			if (!s.IsEmpty())
				wcsncpy_s(mml, mmlCch, s, _TRUNCATE);
		}
	}
	if (!mml[0])
		ScMidiDocToMml(&m_doc, mml, mmlCch);
	ScSessionSaveLastMidi(&m_doc, mml[0] ? mml : NULL);
	HeapFree(GetProcessHeap(), 0, mml);
}

void CSasamiMidiScoreDlg::OnBnClickedOpen()
{
	CFileDialog dlg(TRUE, L"mpsmv", NULL, OFN_FILEMUSTEXIST,
		L"MPSMV/MPW2/MIDI (*.mpsmv;*.mpw2;*.mid;*.midi)|*.mpsmv;*.mpw2;*.mid;*.midi|All|*.*||", this);
	if (dlg.DoModal() != IDOK) return;
	const CString path = dlg.GetPathName();
	if (path.Right(4).CompareNoCase(L".mid") == 0 || path.Right(5).CompareNoCase(L".midi") == 0
		|| path.Right(4).CompareNoCase(L".smf") == 0) {
		ImportStandardMidi(path);
		return;
	}
	SasamiSong song;
	SasamiSongInit(&song);
	if (!SasamiLoadFileW(path, &song)) {
		SasamiSongFree(&song);
		m_status.SetWindowText(LL14(L"開けませんでした", L"Open failed", L"Échec ouverture", L"Apertura non riuscita", L"Error al abrir", L"열기 실패", L"打开失败", L"فشل الفتح", L"Не удалось открыть", L"Öffnen fehlgeschlagen", L"Falha ao abrir", L"Openen mislukt", L"Nie udało się otworzyć", L"Açılamadı"));
		return;
	}
	int trailerN = 0;
	ScMidiVstBindFreeStates(&m_doc.bind);
	if (song.hasMpw3Trailer) {
		m_doc.bind.isMpw3 = 1;
		for (int i = 0; i < 32; i++) {
			wcsncpy_s(m_doc.bind.vstPath[i], song.vstPath[i], _TRUNCATE);
			m_doc.bind.vstProg[i] = song.vstProg[i];
			m_doc.bind.vstBankMsb[i] = song.vstBankMsb[i];
			m_doc.bind.vstBankLsb[i] = song.vstBankLsb[i];
			m_doc.bind.vstForceCh[i] = song.vstForceCh[i];
			if (song.vstCompLen[i] && song.vstComp[i])
				SasamiVstBlobSet(&m_doc.bind.vstComp[i], &m_doc.bind.vstCompLen[i],
					song.vstComp[i], song.vstCompLen[i]);
			if (song.vstCtrlLen[i] && song.vstCtrl[i])
				SasamiVstBlobSet(&m_doc.bind.vstCtrl[i], &m_doc.bind.vstCtrlLen[i],
					song.vstCtrl[i], song.vstCtrlLen[i]);
			if (song.vstPath[i][0]) ++trailerN;
		}
	}
	if (song.titleSjis[0])
		memcpy(m_doc.titleSjis, song.titleSjis, sizeof(m_doc.titleSjis));
	SasamiSongFree(&song);

	/* Inject VST binds from .mpsmv trailer (load + state / SET_PROGRAM). */
	const int applied = VstApplyMpw3Binds(path, 1);
	for (int i = 0; i < 32; i++) {
		if (m_doc.bind.vstPath[i][0])
			ScMidiSetVstLabel(&m_ui, i, m_doc.bind.vstPath[i]);
	}
	RefreshProgLabels();
	InvalidateRect(m_trackRc, FALSE);

	/* HALion Home (Single/Multi) is UI-only — API PC list is empty slots until
	   the user picks Single once (and ideally checks Don't Show Home). */
	int halionPart = 0;
	for (int i = 0; i < 32; i++) {
		const wchar_t* p = m_doc.bind.vstPath[i];
		if (!p[0]) continue;
		if (wcsstr(p, L"HALion") && !wcsstr(p, L"Sonic") && VstLivePartIsLoaded(i + 1)) {
			halionPart = i + 1;
			break;
		}
	}
	CString st;
	if (applied > 0 && halionPart > 0) {
		st.Format(L"Opened %s — %d VST bind(s). HALion: editor→Single Instrument "
			L"(check Don't Show Home), then MediaBay.", (LPCTSTR)path, applied);
		VstLiveEditorOpenAsync(halionPart);
	} else if (applied > 0) {
		st.Format(L"Opened %s — injected %d VST bind(s)", (LPCTSTR)path, applied);
	} else if (trailerN > 0) {
		st.Format(L"Opened %s — trailer has %d path(s) but load failed", (LPCTSTR)path, trailerN);
	} else {
		st.Format(L"Opened %s — no MPW3 VST trailer (notes: Text composer / new on staff)",
			(LPCTSTR)path);
	}
	m_status.SetWindowText(st);
}

static void MidiPreviewStopThunk(void* ctx);

static int ScorePartNeedsTone(const ScMidiDoc& d, int ch)
{
	int notes = 0, prog = 0;
	for (int i = 0; i < d.evCount; i++) {
		if ((int)d.ev[i].ch != ch) continue;
		if (d.ev[i].kind == SC_EV_NOTE) notes = 1;
		if (d.ev[i].kind == SC_EV_PROG && d.ev[i].tick == 0 && d.ev[i].a != 0) prog = 1;
	}
	return (notes && !prog) ? 1 : 0;
}

void CSasamiMidiScoreDlg::OnBnClickedPlay()
{
	/* 再生中にもう一度押すと止める。Space は MP に渡さない。 */
	if (m_ui.previewActive || ScStaffPreviewIsRunning()) {
		AutoArrangeStop();
		m_status.SetWindowText(LL14(L"停止。再生確認でもう一度。", L"Stopped. Preview again to play.", L"Arrêté. Aperçu pour relancer.", L"Fermato. Anteprima per ripartire.", L"Detenido. Vista previa para seguir.",
			L"정지. 미리듣기로 다시.", L"已停止。再按试听。", L"توقف. المعاينة للإعادة.", L"Стоп. Превью — снова.", L"Gestoppt. Vorschau startet erneut.", L"Parado. Prévia de novo.", L"Gestopt. Voorbeeld opnieuw.", L"Zatrzymano. Podgląd ponownie.", L"Durdu. Önizleme yeniden."));
		return;
	}
	/* 未接続かつ 1ch も VST2/VST3 が無いときだけ、設定から経路を選んでコンボも切り替える。
	   KPI 優先なら fm midi。そうでなければ設定の GS、無ければ XG、両方空なら MIDI Mapper。
	   全体の再生優先（midPlayPrefer）は書き換えない。 */
	if (ScStaffScorePreviewOut() == SC_OUT_NONE && !ScoreOutHasAssign()) {
		int sel = 4;
		if (savedata.midPlayPrefer == 0)
			sel = 3;
		else if (ScorePlugFileOk(savedata.vstMultiDll))
			sel = 1;
		else if (ScorePlugFileOk(savedata.vstExtraPath))
			sel = 2;
		m_outBusy = 1;
		if (m_out.GetSafeHwnd()) m_out.SetCurSel(sel);
		m_outBusy = 0;
		if (ApplyScoreOut(sel))
			m_outSel = sel;
		else {
			m_outBusy = 1;
			if (m_out.GetSafeHwnd()) m_out.SetCurSel(0);
			m_outBusy = 0;
		}
	}
	if (ScStaffScorePreviewOut() == SC_OUT_NONE) {
		int bare = 0;
		for (int ch = 0; ch < 32; ch++)
			if (ScorePartNeedsTone(m_doc, ch)) { bare = 1; break; }
		if (bare) {
			AfxMessageBox(LL14(
				L"音源が未接続で、音符のあるパートの音色がまだありません。先に音色を決めてください。このままだとドラムが通常パートとして鳴ります。",
				L"Output is not connected, and a part with notes has no tone yet. Set the tone first. Otherwise the drum part plays as a normal part.",
				L"Sortie non connectée, et une partie avec des notes n'a pas de timbre. Choisissez le timbre d'abord. Sinon la batterie devient une partie normale.",
				L"Uscita non collegata e una parte con note non ha un timbro. Imposta prima il timbro. Altrimenti la batteria diventa una parte normale.",
				L"Sin conexión, y una parte con notas no tiene timbre. Elige el timbre primero. Si no, la batería suena como parte normal.",
				L"음원이 미연결이고, 노트가 있는 파트의 음색이 없습니다. 먼저 음색을 정하세요. 그대로면 드럼이 일반 파트로 납니다.",
				L"音源未连接，且有音符的声部还没有音色。请先选定音色。否则鼓会按普通声部响。",
				L"الخرج غير متصل، وجزء فيه نغمات بلا طابع. حدّد الطابع أولًا. وإلا تُعزف الطبول كجزء عادي.",
				L"Выход не подключён, а у партии с нотами нет тембра. Сначала задайте тембр. Иначе барабаны звучат как обычная партия.",
				L"Ausgang nicht verbunden, und eine Part mit Noten hat noch keinen Klang. Zuerst den Klang wählen. Sonst spielt die Drum-Part normal.",
				L"Saída sem ligação e uma parte com notas ainda sem timbre. Defina o timbre primeiro. Senão a bateria toca como parte normal.",
				L"Uitgang niet verbonden, en een partij met noten heeft nog geen klank. Kies eerst de klank. Anders speelt de drum als normale partij.",
				L"Wyjście niepodłączone, a partia z nutami nie ma barwy. Najpierw ustaw barwę. Inaczej perkusja gra jak zwykła partia.",
				L"Çıkış bağlı değil ve notası olan partinin tınısı yok. Önce tınıyı seçin. Yoksa davul normal parti gibi çalar."),
				MB_OK | MB_ICONINFORMATION);
		}
	}
	ScStaffPreviewBindStop(MidiPreviewStopThunk, this);
	/* Score-local preview from red bar: prefer live host (VST OK), wavout fallback. */
	VstLiveMonitorStop();
	SyncFxBindsToLive();
	for (int i = 0; i < m_ui.trackCount; i++)
		ScStaffApplyStripToDocMidi(&m_doc, i, &m_ui);
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH, m_ui.markerTick)) {
		if (VstLivePartIsLoaded(1) || VstLiveAnyRemotePart())
			VstLiveMonitorEnsure();
		return;
	}
	MmBindVstActiveSlot();
	VstApplyMpw3Binds(path, 0);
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
		VstLiveMonitorEnsure();
		return;
	}
	SetPreviewBtn(1);
	VstLiveMonitorStop();
	PushDocToText();
	SetTimer(kScPreviewTimer, 16, NULL);
	CString st;
	st.Format(LL14(L"プレビュー tick %u — 停止ボタンか Space（譜面が止める）", L"Preview tick %u — Stop button or Space (score stops it)", L"Aperçu tick %u — Stop ou Espace", L"Anteprima tick %u — Stop o Spazio", L"Vista previa tick %u — Detener o Espacio",
		L"미리듣기 tick %u — 정지 또는 Space", L"预览 tick %u — 停止或 Space", L"معاينة tick %u — إيقاف أو Space", L"Превью tick %u — Стоп или Space", L"Vorschau tick %u — Stopp oder Leertaste", L"Prévia tick %u — Parar ou Espaço", L"Voorbeeld tick %u — Stop of Spatie", L"Podgląd tick %u — Stop lub Spacja", L"Önizleme tick %u — Dur veya Space"),
		(unsigned)m_ui.markerTick);
	m_status.SetWindowText(st);
	InvalidateRect(m_bodyRc, FALSE);
}

/* その場再生の範囲決定: (1)時間範囲選択 (2)ループA–B (3)選択音符の外接 (4)現在カーソル小節。 */
int CSasamiMidiScoreDlg::ComputePreviewRange(uint32_t* pT0, uint32_t* pT1)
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
			if (e.kind != SC_EV_NOTE && e.kind != SC_EV_REST && e.kind != SC_EV_TIE) continue;
			if (e.tick < lo) lo = e.tick;
			const uint32_t end = e.tick + (e.dur ? e.dur : 1u);
			if (end > hi) hi = end;
			found = 1;
		}
		if (found) { t0 = lo; t1 = hi; }
	}
	if (t1 <= t0) {
		/* 現在カーソル小節。 */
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
void CSasamiMidiScoreDlg::PreviewRangeInstant()
{
	uint32_t t0 = 0, t1 = 0;
	if (!ComputePreviewRange(&t0, &t1)) return;
	if (m_ui.previewActive) {
		AutoArrangeStop();
	}
	ScStaffPreviewBindStop(MidiPreviewStopThunk, this);
	VstLiveMonitorStop();
	SyncFxBindsToLive();
	for (int i = 0; i < m_ui.trackCount; i++)
		ScStaffApplyStripToDocMidi(&m_doc, i, &m_ui);
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH, t0, t1)) {
		if (VstLivePartIsLoaded(1) || VstLiveAnyRemotePart())
			VstLiveMonitorEnsure();
		return;
	}
	MmBindVstActiveSlot();
	VstApplyMpw3Binds(path, 0);
	/* プレイヘッド原点を範囲先頭に合わせる(赤バー追従の基準)。 */
	m_ui.markerTick = t0;
	int ok = ScStaffPreviewViaHost(path, &m_ui, m_doc.tempoT);
	if (!ok)
		ok = ScStaffPreviewViaWavout(path, &m_ui, m_doc.tempoT);
	if (!ok) {
		m_ui.previewActive = 0;
		SetPreviewBtn(0);
		m_status.SetWindowText(LL14(L"範囲試聴に失敗（ホスト／wavout）", L"Range preview failed (host / wavout)", L"Échec aperçu plage", L"Anteprima intervallo non riuscita", L"Falló vista previa de rango",
			L"범위 미리듣기 실패", L"范围试听失败", L"فشل معاينة النطاق", L"Превью диапазона не удалось", L"Bereichsvorschau fehlgeschlagen", L"Falha na prévia do intervalo", L"Bereikvoorbeeld mislukt", L"Podgląd zakresu nieudany", L"Aralık önizleme başarısız"));
		VstLiveMonitorEnsure();
		return;
	}
	SetPreviewBtn(1);
	VstLiveMonitorStop();
	PushDocToText();
	SetTimer(kScPreviewTimer, 16, NULL);
	CString st;
	st.Format(LL14(L"範囲試聴 tick %u–%u — Spaceで停止", L"Range preview tick %u–%u — Space to stop", L"Aperçu plage tick %u–%u — Espace = stop", L"Anteprima intervallo tick %u–%u — Spazio = stop", L"Vista previa rango tick %u–%u — Espacio = stop",
		L"범위 미리듣기 tick %u–%u — Space 정지", L"范围试听 tick %u–%u — Space停止", L"معاينة النطاق tick %u–%u — Space للإيقاف", L"Превью диапазона tick %u–%u — Space = стоп", L"Bereichsvorschau tick %u–%u — Leertaste = Stop", L"Prévia intervalo tick %u–%u — Espaço = parar", L"Bereikvoorbeeld tick %u–%u — Spatie = stop", L"Podgląd zakresu tick %u–%u — Spacja = stop", L"Aralık önizleme tick %u–%u — Space = dur"),
		(unsigned)t0, (unsigned)t1);
	m_status.SetWindowText(st);
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::OnBnClickedMark()
{
	m_ui.transportMode = 1;
	m_status.SetWindowText(LL14(L"ルーラークリック＝再生開始マーカー", L"Click ruler = play-from marker", L"Clic règle = marqueur de départ", L"Clic righello = marcatore di inizio", L"Clic regla = marcador de inicio", L"눈금자 클릭 = 재생 시작 마커", L"点击标尺＝播放起点标记", L"نقر المسطرة = علامة بدء التشغيل", L"Клик по линейке = маркер старта", L"Klick Lineal = Startmarkierung", L"Clique na régua = marcador de início", L"Klik liniaal = startmarkering", L"Klik linijki = znacznik startu", L"Cetvele tıkla = başlangıç işareti"));
}

void CSasamiMidiScoreDlg::OnBnClickedLoopA()
{
	m_ui.transportMode = 2;
	m_status.SetWindowText(LL14(L"ルーラークリックでループA", L"Click ruler for loop A", L"Clic règle pour boucle A", L"Clic righello per loop A", L"Clic regla para bucle A", L"눈금자 클릭으로 루프 A", L"点击标尺设置循环A", L"نقر المسطرة لحلقة A", L"Клик по линейке для цикла A", L"Klick Lineal für Schleife A", L"Clique na régua para loop A", L"Klik liniaal voor lus A", L"Klik linijki dla pętli A", L"Döngü A için cetvele tıkla"));
}

void CSasamiMidiScoreDlg::OnBnClickedLoopB()
{
	m_ui.transportMode = 3;
	m_status.SetWindowText(LL14(L"ルーラークリックでループB", L"Click ruler for loop B", L"Clic règle pour boucle B", L"Clic righello per loop B", L"Clic regla para bucle B", L"눈금자 클릭으로 루프 B", L"点击标尺设置循环B", L"نقر المسطرة لحلقة B", L"Клик по линейке для цикла B", L"Klick Lineal für Schleife B", L"Clique na régua para loop B", L"Klik liniaal voor lus B", L"Klik linijki dla pętli B", L"Döngü B için cetvele tıkla"));
}

void CSasamiMidiScoreDlg::OnBnClickedLoopClr()
{
	m_ui.loopATick = -1;
	m_ui.loopBTick = -1;
	m_ui.transportMode = 0;
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::OnBnClickedShowAll()
{
	m_ui.showCh32 ^= 1;
	m_btnShowAll.SetWindowText(m_ui.showCh32 ? L"16ch" : L"32ch");
	UpdateScrollBars();
	InvalidateRect(m_bodyRc, FALSE);
	m_status.SetWindowText(m_ui.showCh32
		? CString(LL14(L"全32 MIDIチャンネル表示", L"Showing all MIDI 1-32", L"Canaux MIDI 1-32", L"Canali MIDI 1-32", L"Canales MIDI 1-32",
			L"MIDI 1-32 표시", L"显示全部 MIDI 1-32", L"MIDI 1-32", L"MIDI 1-32", L"Alle MIDI 1-32", L"MIDI 1-32", L"MIDI 1-32", L"MIDI 1-32", L"MIDI 1-32"))
		: CString(LL14(L"MIDI 1-16 表示", L"Showing MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16",
			L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16", L"MIDI 1-16")));
}

void CSasamiMidiScoreDlg::OnBnClickedFx()
{
	int part = m_curCh + 1;
	if (m_curCh >= 0 && m_curCh < 32 && m_doc.trackPart[m_curCh] != 0xFF)
		part = (int)m_doc.trackPart[m_curCh] + 1;
	if (part < 1) part = 1;
	if (part > 32) part = 32;
	SyncFxBindsToLive();
	CSasamiInsertFxDlg::OpenOwned(this, &m_doc, part);
}

void CSasamiMidiScoreDlg::PumpPreviewTick()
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
		KillTimer(kScPreviewTimer);
		SetPreviewBtn(0);
	}
}

void CSasamiMidiScoreDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == kScPreviewTimer) {
		const uint32_t prevTk = m_ui.playheadTick;
		if (ScStaffSyncPreviewPlayheadEx(&m_ui, m_doc.tempoT, m_doc.ev, m_doc.evCount)) {
			const int sx = m_ui.scrollX;
			const int sy = m_ui.scrollY;
			ApplyFollowScroll();
			ApplyMuteSoloToLive();
			if (m_ui.scrollX != sx || m_ui.scrollY != sy)
				UpdateScrollBars();
			if ((prevTk / (uint32_t)(SC_PPQN / 4)) != (m_ui.playheadTick / (uint32_t)(SC_PPQN / 4)))
				UpdateInfoBar();
			InvalidateRect(m_bodyRc, FALSE);
			if (m_ui.showRollSplit) InvalidateRect(m_rollRc, FALSE);
		}
		/* Preview finished — return SHM drain to editor monitor. */
		if (ScStaffPreviewFinished(&m_ui)) {
			KillTimer(kScPreviewTimer);
			SetPreviewBtn(0);
		}
		return;
	}
	if (nIDEvent == kScMetroTimer) {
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
	if (nIDEvent == 9122) {
		VstLivePollRemoteEditorClosed();
		return;
	}
	if (nIDEvent == 9123) {
		KillTimer(9123);
		const int part = m_pendingEdOpenPart;
		m_pendingEdOpenPart = 0;
		if (part >= 1 && part <= 32)
			PostMessage(WM_APP + 7204, (WPARAM)part, 1);
		return;
	}
	if (nIDEvent == 9124) {
		KillTimer(9124);
		PushDocToText();
		return;
	}
	if (nIDEvent == 9125) {
		KillTimer(9125);
		CSasamiNotePaletteDlg::OpenComposerPalettes(this);
		return;
	}
	if (nIDEvent == 9121) {
		KillTimer(9121);
		const int part = m_pendingEdClosePart;
		const int prog = m_pendingEdCloseProg;
		m_pendingEdClosePart = 0;
		if (part >= 1 && part <= 32) {
			unsigned char* comp = NULL; int compLen = 0;
			unsigned char* ctrl = NULL; int ctrlLen = 0;
			const int got = VstLiveCaptureStates(part, &comp, &compLen, &ctrl, &ctrlLen);
			if (got) {
				ScMidiVstBindSetState(&m_doc.bind, part - 1, comp, (uint32_t)compLen,
					ctrl, (uint32_t)ctrlLen);
				m_doc.bind.isMpw3 = 1;
				PushDocToText();
				CString st;
				st.Format(L"VST editor closed — part %d: state → score/text (%u+%u bytes)",
					part, (unsigned)m_doc.bind.vstCompLen[part - 1],
					(unsigned)m_doc.bind.vstCtrlLen[part - 1]);
				m_status.SetWindowText(st);
			} else {
				CString st;
				wchar_t path[520]; path[0] = 0;
				VstLivePartGetPath(part, path, 520);
				if (wcsstr(path, L"SampleTank") || wcsstr(path, L"Sample Tank") ||
					wcsstr(path, L"Kontakt"))
					st.Format(L"VST editor closed — part %d SampleTank/Kontakt (no state chunk yet)",
						part);
				else if (prog >= 0)
					st.Format(L"VST editor closed — part %d prog %d (no state chunk)", part, prog);
				else
					st.Format(L"VST editor closed — part %d (pick a patch in the editor, then close)", part);
				m_status.SetWindowText(st);
				PushDocToText();
			}
			if (comp) free(comp);
			if (ctrl) free(ctrl);
		}
		PostMessage(WM_VST_LIVE_EDITOR_CLOSED_UI, (WPARAM)part, (LPARAM)prog);
		return;
	}
	CCustomBlurDialogExBase::OnTimer(nIDEvent);
}

LRESULT CSasamiMidiScoreDlg::OnNoteProps(WPARAM w, LPARAM l)
{
	if (w == 1) {
		SyncPropFromSel();
		InvalidateRect(m_bodyRc, FALSE);
	} else if (w == 2 && l >= 1 && l <= 32) {
		wchar_t path[520];
		path[0] = 0;
		if (!VstLivePartGetPath((int)l, path, 520) || !path[0])
			wcsncpy_s(path, m_doc.bind.vstPath[(int)l - 1], _TRUNCATE);
		if (path[0]) {
			wcsncpy_s(m_doc.bind.vstPath[(int)l - 1], path, _TRUNCATE);
			ScMidiSetVstLabel(&m_ui, (int)l - 1, path);
		} else {
			ScMidiSetVstLabel(&m_ui, (int)l - 1, NULL);
			m_doc.bind.vstPath[(int)l - 1][0] = 0;
		}
		m_doc.bind.isMpw3 = 1;
		if (VstLivePartIsLoaded((int)l)) {
			m_doc.bind.vstForceCh[(int)l - 1] = VstLiveSendChannel((int)l);
			/* Multi/remote (SC-VA VST2): never ProgramCurrent — Host32 PROGRAMS
			   IPC freezes. Keep bind prog from tone map / score. */
			if (!VstLivePartIsMulti((int)l) && path[0] &&
				!VstDetectMultiTimbral(path)) {
				const int cur = VstLiveProgramCurrent((int)l);
				if (cur >= 0)
					m_doc.bind.vstProg[(int)l - 1] = cur;
			}
		}
		RefreshProgLabels();
		InvalidateRect(m_trackRc, FALSE);
	} else if (w == 4 && l >= 1 && l <= 32) {
		/* From note-props VST: Assign (tone map / editor). NotifyVstResult inside. */
		OpenVstForPart((int)l, 0);
	}
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnExcRpnChanged(WPARAM, LPARAM)
{
	RefreshStrip();
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	InvalidateRect(m_bodyRc, FALSE);
	PushDocToText();
	PersistSession();
	m_status.SetWindowText(LL14(L"Exc/RPNイベントを挿入しました", L"Inserted Exc/RPN event", L"Événement Exc/RPN inséré", L"Evento Exc/RPN inserito", L"Evento Exc/RPN insertado", L"Exc/RPN 이벤트 삽입", L"已插入 Exc/RPN 事件", L"تم إدراج حدث Exc/RPN", L"Вставлено событие Exc/RPN", L"Exc/RPN-Ereignis eingefügt", L"Evento Exc/RPN inserido", L"Exc/RPN-event ingevoegd", L"Wstawiono zdarzeńie Exc/RPN", L"Exc/RPN olayı eklendi"));
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnInsertFxChanged(WPARAM, LPARAM)
{
	SyncFxBindsToLive();
	SyncStripCombos();
	PushDocToText();
	PersistSession();
	m_status.SetWindowText(LL14(L"インサートFXを更新しました", L"Insert FX updated", L"Insert FX mis à jour", L"Insert FX aggiornato", L"Insert FX actualizado", L"인서트 FX 업데이트", L"插入FX已更新", L"تم تحديث Insert FX", L"Insert FX обновлён", L"Insert-FX aktualisiert", L"Insert FX atualizado", L"Insert-FX bijgewerkt", L"Zaktualizowano Insert FX", L"Insert FX güncellendi"));
	return 0;
}

void CSasamiMidiScoreDlg::OnBnClickedHelp()
{
	CSasamiCmdHelpDlg::Show(this, CSasamiCmdHelpDlg::kTabScore1);
}

void CSasamiMidiScoreDlg::ImportStandardMidi(const wchar_t* pathOpt)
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
	ScMidiDoc* tmp = (ScMidiDoc*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScMidiDoc));
	if (!tmp) return;
	int dropped = 0;
	if (!ScMidiDocFromSmfFile(tmp, path, &dropped)) {
		ScMidiDocClear(tmp);
		HeapFree(GetProcessHeap(), 0, tmp);
		m_status.SetWindowText(LL14(L"標準MIDIを読めませんでした", L"Could not read standard MIDI",
			L"Lecture MIDI impossible", L"Lettura MIDI non riuscita", L"No se pudo leer el MIDI",
			L"표준 MIDI를 읽지 못했습니다", L"无法读取标准MIDI", L"تعذر قراءة MIDI", L"Не удалось прочитать MIDI",
			L"MIDI konnte nicht gelesen werden", L"Falha ao ler o MIDI", L"MIDI lezen mislukt",
			L"Nie udało się odczytać MIDI", L"Standart MIDI okunamadı"));
		return;
	}
	{
		VstMidiListPeek pk;
		memset(&pk, 0, sizeof(pk));
		if (VstMidiPeekListMarks(path, &pk))
			tmp->gsMap = ScGsMapFromPeek(&pk);
		if (tmp->gsMap >= 1)
			ScApplyGsMapBanks(tmp, tmp->gsMap);
	}
	LoadFromDoc(*tmp, 0);
	for (int ch = 0; ch < 32; ch++) {
		if (!ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, ch, 0)) continue;
		m_ui.clef[ch] = 3;
		m_ui.clefAuto[ch] = 0;
	}
	{
		int hi = 0;
		for (int i = 0; i < m_doc.evCount; i++) {
			if (m_doc.ev[i].ch >= 16) { hi = 1; break; }
		}
		if (!hi && m_doc.bind.dualPort) hi = 1;
		if (hi) {
			m_ui.showCh32 = 1;
			if (m_btnShowAll.GetSafeHwnd())
				m_btnShowAll.SetWindowText(L"16ch");
			UpdateScrollBars();
			if (m_bodyRc.Width() > 0)
				InvalidateRect(m_bodyRc, FALSE);
		}
	}
	ScMidiDocClear(tmp);
	HeapFree(GetProcessHeap(), 0, tmp);
	PushDocToText();
	PersistSession();
	CString st;
	CString drumList;
	for (int ch = 0; ch < 32; ch++) {
		if (!ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, ch, 0)) continue;
		CString one;
		one.Format(L"%d", ch + 1);
		if (!drumList.IsEmpty()) drumList += L",";
		drumList += one;
	}
	st.Format(LL14(L"標準MIDIを譜面に入れました（捨てた音符 %d）", L"Imported standard MIDI onto the score (dropped %d notes)",
		L"MIDI importé sur la partition (%d notes écartées)", L"MIDI importato nello spartito (%d note scartate)",
		L"MIDI importado a la partitura (%d notas omitidas)", L"표준 MIDI를 악보에 넣었습니다 (버린 음표 %d)",
		L"已将标准MIDI写入乐谱（丢弃 %d 个音）", L"استُورد MIDI إلى النوتة (أُسقط %d)", L"MIDI перенесён на ноты (отброшено %d)",
		L"Standard-MIDI in die Partitur (%d Noten verworfen)", L"MIDI importado para a pauta (%d notas omitidas)",
		L"Standaard-MIDI op de partituur (%d noten weggelaten)", L"MIDI na pięciolinię (pominięto %d)",
		L"Standart MIDI partisyona alındı (%d nota atıldı)"), dropped);
	if (m_doc.gsMap >= 1 && m_doc.gsMap <= 5) {
		static const wchar_t* name[] = { L"", L"SC-55", L"SC-88", L"SC-88Pro", L"SC-8820/8850", L"XG" };
		st += L"  ";
		st += name[m_doc.gsMap];
	}
	if (!drumList.IsEmpty()) {
		st += L"  ";
		st += LL14(L"ドラム MIDI ", L"Drum MIDI ", L"Batterie MIDI ", L"Batteria MIDI ", L"Batería MIDI ",
			L"드럼 MIDI ", L"鼓 MIDI ", L"طبول MIDI ", L"Барабаны MIDI ", L"Drum MIDI ",
			L"Bateria MIDI ", L"Drum MIDI ", L"Perkusja MIDI ", L"Davul MIDI ");
		st += drumList;
	}
	m_status.SetWindowText(st);
}

void CSasamiMidiScoreDlg::ExportStandardMidi()
{
	/* 試し聴き中に同じテンポラリを上書きすると、止める側が戻らなくなる。 */
	if (m_ui.previewActive || ScStaffPreviewIsRunning())
		AutoArrangeStop();
	wchar_t built[MAX_PATH];
	if (!BuildToTemp(built, MAX_PATH))
		return;
	const int hint = SasamiConvertPathToMidiFile(built, NULL, 0, -1);
	wchar_t dest[MAX_PATH];
	wcscpy_s(dest, L"score.mid");
	int loops = 1;
	if (!hint || !SasamiMidiPickSave(GetSafeHwnd(), dest, MAX_PATH, hint == 2, &loops)) {
		if (!hint)
			m_status.SetWindowText(LL14(L"標準MIDIへ変換できませんでした", L"Could not convert to standard MIDI",
				L"Conversion MIDI impossible", L"Conversione MIDI non riuscita", L"No se pudo convertir a MIDI",
				L"표준 MIDI 변환 실패", L"无法转为标准MIDI", L"تعذر التحويل إلى MIDI", L"Не удалось преобразовать в MIDI",
				L"MIDI-Konvertierung fehlgeschlagen", L"Falha ao converter para MIDI", L"Omzetten naar MIDI mislukt",
				L"Nie udało się przekonwertować na MIDI", L"Standart MIDI'ye çevrilemedi"));
		return;
	}
	wchar_t mid[MAX_PATH];
	mid[0] = 0;
	if (!SasamiConvertPathToMidiFile(built, mid, MAX_PATH, loops) || !mid[0]) {
		m_status.SetWindowText(LL14(L"標準MIDIへ変換できませんでした", L"Could not convert to standard MIDI",
			L"Conversion MIDI impossible", L"Conversione MIDI non riuscita", L"No se pudo convertir a MIDI",
			L"표준 MIDI 변환 실패", L"无法转为标准MIDI", L"تعذر التحويل إلى MIDI", L"Не удалось преобразовать в MIDI",
			L"MIDI-Konvertierung fehlgeschlagen", L"Falha ao converter para MIDI", L"Omzetten naar MIDI mislukt",
			L"Nie udało się przekonwertować na MIDI", L"Standart MIDI'ye çevrilemedi"));
		return;
	}
	if (!CopyFileW(mid, dest, FALSE)) {
		m_status.SetWindowText(LL14(L"書き込みに失敗しました", L"Write failed", L"Échec écriture", L"Scrittura non riuscita", L"Error al escribir",
			L"쓰기 실패", L"写入失败", L"فشل الكتابة", L"Ошибка записи", L"Schreiben fehlgeschlagen",
			L"Falha ao gravar", L"Schrijven mislukt", L"Zapis nieudany", L"Yazma başarısız"));
		return;
	}
	int vst3 = 0;
	for (int i = 0; i < 32; i++) {
		const wchar_t* p = m_doc.bind.vstPath[i];
		if (p[0] && wcsstr(p, L".vst3"))
			vst3 = 1;
	}
	if (vst3)
		m_status.SetWindowText(LL14(
			L"標準MIDIを書き出しました。VST3の音色状態はSMFに入らないのでピアノになります",
			L"Wrote standard MIDI. VST3 timbre state is not in SMF, so it plays as piano",
			L"MIDI écrit. L'état VST3 n'est pas dans le SMF (piano)",
			L"MIDI scritto. Lo stato VST3 non è nel SMF (piano)",
			L"MIDI escrito. El estado VST3 no está en el SMF (piano)",
			L"표준 MIDI 저장. VST3 음색 상태는 SMF에 없어 피아노가 됩니다",
			L"已写出标准MIDI。VST3音色状态不在SMF中，会变成钢琴",
			L"كُتب MIDI. حالة VST3 ليست في SMF (بيانو)",
			L"MIDI записан. Состояние VST3 не входит в SMF (пианино)",
			L"Standard-MIDI geschrieben. VST3-Klangzustand ist nicht im SMF (Klavier)",
			L"MIDI gravado. O estado VST3 não entra no SMF (piano)",
			L"Standaard-MIDI geschreven. VST3-klank staat niet in het SMF (piano)",
			L"Zapisano MIDI. Stan VST3 nie wchodzi do SMF (fortepian)",
			L"Standart MIDI yazıldı. VST3 tını durumu SMF'de yok (piyano)"));
	else
		m_status.SetWindowText(LL14(
			L"標準MIDIを書き出しました（VST2のプログラム／バンクはSMFの音色として入ります）",
			L"Wrote standard MIDI (VST2 program/bank travel as SMF timbre)",
			L"MIDI écrit (programme/banque VST2 dans le SMF)",
			L"MIDI scritto (programma/banco VST2 nel SMF)",
			L"MIDI escrito (programa/banco VST2 en el SMF)",
			L"표준 MIDI 저장 (VST2 프로그램/뱅크는 SMF 음색)",
			L"已写出标准MIDI（VST2程序/库作为SMF音色）",
			L"كُتب MIDI (برنامج/بنك VST2 داخل SMF)",
			L"MIDI записан (программа/банк VST2 в SMF)",
			L"Standard-MIDI geschrieben (VST2-Programm/Bank im SMF)",
			L"MIDI gravado (programa/banco VST2 no SMF)",
			L"Standaard-MIDI geschreven (VST2-programma/bank in SMF)",
			L"Zapisano MIDI (program/bank VST2 w SMF)",
			L"Standart MIDI yazıldı (VST2 program/bank SMF tınısı)"));
}

void CSasamiMidiScoreDlg::OnBnClickedExport()
{
	wchar_t path[MAX_PATH];
	if (!BuildToTemp(path, MAX_PATH)) return;
	ScOpenAudioExport(this, path);
}

void CSasamiMidiScoreDlg::OnContextMenu(CWnd* pWnd, CPoint point)
{
	CPoint client = point;
	ScreenToClient(&client);
	if (m_ui.tool == SC_TOOL_PENCIL || m_ui.tool == SC_TOOL_TEMPO) {
		/* 置いてある音符の上は従来のメニュー。空きは音符モードを外すだけでメニューは出さない。 */
		int onNote = 0;
		if (m_gridRc.PtInRect(client)) {
			int hitTr = -1;
			if (ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, client, &hitTr) >= 0)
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
	/* 左トラック列 → 譜面五線（音符／空き／Prog帯）の順で、右クリック位置のパートを取る */
	int tr = ScStaffHitTrack(m_trackRc, &m_ui, client);
	if (tr < 0) {
		int hitTr = -1;
		ScStaffHitNote(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, client, &hitTr);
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
		const int ctrl = ScStaffHitScoreCtrl(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, client, &mtr);
		if (ctrl >= 0 && ctrl < m_doc.evCount) {
			const uint8_t k = m_doc.ev[ctrl].kind;
			if (ScStaffIsStaffMarkKind(k, 0)
				|| k == SC_EV_PROG || k == SC_EV_BANK || k == SC_EV_RPN || k == SC_EV_NRPN
				|| k == SC_EV_SYSEX || k == SC_EV_VOL || k == SC_EV_PAN || k == SC_EV_VELO)
				markEv = ctrl;
			if (tr < 0 && mtr >= 0) tr = mtr;
		}
		delN = ScStaffCollectStaffMarksAt(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, client, delMarks, 16);
		if (delN > 0) {
			markEv = delMarks[delN - 1]; /* top of stack */
			if (tr < 0) tr = (int)m_doc.ev[markEv].ch;
		} else if (markEv < 0) {
			const int sm = ScStaffHitStaffMark(m_gridRc, &m_ui, m_doc.ev, m_doc.evCount, 0, client, &mtr);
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
		LL14(L"再生・範囲試聴・小節移動・A-B繰り返し再生の設定", L"Playback, range preview, bar jump, and A-B loop controls",
			L"Lecture, plage, saut de mesure et boucle A-B", L"Riproduzione, intervallo, salto battuta e loop A-B", L"Reproducción, rango, salto y bucle A-B",
			L"재생·범위 시청·마디 이동·A-B 루프", L"播放、范围试听、跳转小节与 A-B 循环", L"التشغيل والقفز والحلقة", L"Воспроизведение, переход и цикл A-B", L"Wiedergabe, Taktsprung & A-B-Schleife",
			L"Reprodução, salto e loop A-B", L"Afspelen, maatsprong en A-B-lus", L"Odtwarzanie, skok i pętla A-B", L"Çalma, atlama ve A-B döngüsü"));
	play->AddCommand(IDC_SASAMI_MIDI_PLAY, LL14(
		L"マーカーから再生\tSpace", L"Play from marker\tSpace", L"Lecture depuis le marqueur\tEspace", L"Play dal marcatore\tSpazio", L"Reproducir desde marcador\tEspacio",
		L"마커부터 재생\tSpace", L"从标记播放\tSpace", L"تشغيل من العلامة\tSpace", L"Играть с маркера\tSpace", L"Ab Markierung\tLeertaste",
		L"Tocar do marcador\tEspaço", L"Spelen vanaf markering\tSpatie", L"Odtwórz od znacznika\tSpacja", L"İşaretten çal\tSpace"),
		LL14(L"赤いマーカー位置から曲を再生（または停止）します", L"Play or stop the song starting from the red marker",
			L"Lire/arrêter depuis le marqueur rouge", L"Riproduci/ferma dal marcatore", L"Reproducir/detener desde marcador", L"빨간 마커 위치부터 재생/정지", L"从红线标记处播放或停止", L"تشغيل من العلامة الحمراء", L"Воспроизвести с красного маркера", L"Ab roter Markierung starten/stoppen", L"Tocar do marcador vermelho", L"Afspelen vanaf rode markering", L"Odtwórz od czerwonego znacznika", L"Kırmızı işaretten çal/dur"));
	play->AddCommand(9089, LL14(
		L"範囲をその場再生\tShift+Space", L"Preview range here\tShift+Space", L"Aperçu de la plage\tShift+Espace", L"Anteprima intervallo\tShift+Spazio", L"Vista previa del rango\tShift+Espacio",
		L"범위 즉시 재생\tShift+Space", L"就地试听范围\tShift+Space", L"معاينة النطاق\tShift+Space", L"Прослушать диапазон\tShift+Space", L"Bereich sofort anhören\tUmschalt+Leer",
		L"Prévia do intervalo\tShift+Espaço", L"Bereik direct beluisteren\tShift+Spatie", L"Odsłuchaj zakres\tShift+Spacja", L"Aralığı burada çal\tShift+Space"),
		LL14(L"選択中の範囲（無ければ現在の小節）だけを全パートですぐ聴きます", L"Audition only the selected range (or current bar) with all parts",
			L"Écouter seulement la sélection ou la mesure courante", L"Ascolta solo l'intervallo o la battuta corrente", L"Escuchar solo la selección o el compás actual", L"선택 범위나 현재 마디만 바로 듣습니다", L"仅试听选区或当前小节", L"معاينة النطاق فقط", L"Прослушать только выделение или текущий такт", L"Nur Auswahl oder aktuellen Takt anhören", L"Ouvir apenas a seleção ou compasso", L"Alleen selectie of maat beluisteren", L"Odsłuchaj tylko zaznaczenie lub takt", L"Sadece seçimi veya ölçüyü dinle"));
	play->AddCommand(9090, LL14(
		L"小節へジャンプ…\tCtrl+G", L"Go to bar…\tCtrl+G", L"Aller à la mesure…\tCtrl+G", L"Vai alla battuta…\tCtrl+G", L"Ir al compás…\tCtrl+G",
		L"마디로 이동…\tCtrl+G", L"跳到小节…\tCtrl+G", L"الانتقال إلى المازورة…\tCtrl+G", L"К такту…\tCtrl+G", L"Zum Takt…\tStrg+G",
		L"Ir ao compasso…\tCtrl+G", L"Ga naar maat…\tCtrl+G", L"Idź do taktu…\tCtrl+G", L"Ölçüye git…\tCtrl+G"),
		LL14(L"指定した小節番号へ画面とマーカーを一気に移動します", L"Jump directly to any bar number",
			L"Sauter à un numéro de mesure", L"Salta a una battuta", L"Saltar a un número de compás", L"지정한 마디 번호로 이동합니다", L"直接跳转到指定小节号", L"القفز إلى رقم مازورة", L"Перейти к указанному такту", L"Direkt zu einem Takt springen", L"Ir para um número de compasso", L"Direct naar maatnummer springen", L"Przejdź do numeru taktu", L"Belirli ölçü numarasına atla"));
	play->AddSeparator();
	play->AddCommand(9025, LL14(
		L"再生ループAをここへ", L"Set preview loop A here", L"Boucle A d'aperçu ici", L"Loop A anteprima qui", L"Bucle A de vista aquí",
		L"미리듣기 루프 A 여기로", L"预览循环A到此处", L"حلقة A هنا", L"Превью A сюда", L"Vorschau-Schleife A hier",
		L"Loop A de prévia aqui", L"Voorbeeld-lus A hier", L"Podgląd pętli A tutaj", L"Önizleme döngü A buraya"),
		LL14(L"右クリックした位置を A-B 繰り返し再生の開始点（A）にします", L"Set clicked position as A-B repeat loop start (A)",
			L"Définir ce point comme début de boucle A", L"Imposta questo punto come inizio loop A", L"Fijar este punto como inicio A", L"클릭한 위치를 반복 시작점 A로 설정", L"将此处设为 A-B 循环起点", L"تعيين بداية الحلقة A هنا", L"Установить начало цикла A здесь", L"Diese Stelle als Schleifenstart A setzen", L"Definir início do loop A aqui", L"Lusbegin A hier plaatsen", L"Ustaw początek pętli A tutaj", L"Döngü başlangıcı A'yı buraya koy"));
	play->AddCommand(9026, LL14(
		L"再生ループBをここへ", L"Set preview loop B here", L"Boucle B d'aperçu ici", L"Loop B anteprima qui", L"Bucle B de vista aquí",
		L"미리듣기 루프 B 여기로", L"预览循环B到此处", L"حلقة B هنا", L"Превью B сюда", L"Vorschau-Schleife B hier",
		L"Loop B de prévia aqui", L"Voorbeeld-lus B hier", L"Podgląd pętli B tutaj", L"Önizleme döngü B buraya"),
		LL14(L"右クリックした位置を A-B 繰り返し再生の終了点（B）にします", L"Set clicked position as A-B repeat loop end (B)",
			L"Définir ce point comme fin de boucle B", L"Imposta questo punto come fine loop B", L"Fijar este punto como fin B", L"클릭한 위치를 반복 끝점 B로 설정", L"将此处设为 A-B 循环终点", L"تعيين نهاية الحلقة B هنا", L"Установить конец цикла B здесь", L"Diese Stelle als Schleifenende B setzen", L"Definir fim do loop B aqui", L"Luseinde B hier plaatsen", L"Ustaw koniec pętli B tutaj", L"Döngü sonu B'yi buraya koy"));
	if (tr >= 0) {
		CCustomPopupMenu* part = menu.AddSubMenu(LL14(
			L"パート", L"Part", L"Partie", L"Parte", L"Parte",
			L"파트", L"声部", L"جزء", L"Партия", L"Part",
			L"Parte", L"Partij", L"Partia", L"Parti"),
			LL14(L"このチャンネルの音色・VST・FX・ミュート・ソロ・譜表を設定します", L"Configure tone, VST, FX, mute/solo, and clef for this part",
				L"Timbre, VST, FX, muet/solo et clé de cette partie", L"Timbro, VST, FX, muto/solo e chiave", L"Timbre, VST, FX, silenciar/solo y clave", L"이 파트의 음색·VST·FX·뮤트·보표 설정", L"设置该声部的音色、VST、FX、静音与谱号", L"إعدادات الصوت والجزء", L"Настройки тембра, VST, FX и ключа партии", L"Klang, VST, FX, Mute/Solo & Schlüssel", L"Timbre, VST, FX, mudo/solo e clave", L"Klank, VST, FX, dempen en sleutel", L"Barwa, VST, FX, wyciszenie i klucz", L"Tını, VST, FX, sessiz/solo ve anahtar"));
		part->AddCommand(9010, LL14(
			L"音色設定…", L"Tone settings…", L"Réglage du timbre…", L"Impostazioni timbro…", L"Ajustes de timbre…",
			L"음색 설정…", L"音色设置…", L"إعدادات الطابع…", L"Настройки тембра…", L"Klang-Einstellungen…",
			L"Ajustes de timbre…", L"Klankinstellungen…", L"Ustawienia barwy…", L"Tını ayarları…"),
			LL14(L"このパートの楽器（ピアノ・ギター・ストリングス等）やバンク番号を選びます", L"Choose instrument / program and bank number for this part",
				L"Choisir l'instrument de cette partie", L"Scegli strumento e banco", L"Elegir instrumento y banco", L"악기(음색)와 뱅크 번호 선택", L"选择该声部的乐器音色与音色库", L"اختيار الآلة الموسيقية", L"Выбрать инструмент и банк тембров", L"Instrument und Bank für diesen Part wählen", L"Escolher instrumento e banco", L"Instrument en bank kiezen", L"Wybierz instrument i bank", L"Enstrüman ve bank seç"));
		{
			wchar_t livePath[520];
			livePath[0] = 0;
			if (VstLivePartIsLoaded(tr + 1))
				VstLivePartGetPath(tr + 1, livePath, 520);
			const wchar_t* chk = livePath[0] ? livePath : m_doc.bind.vstPath[tr];
			const size_t n = chk ? wcslen(chk) : 0;
			if (n >= 5 && _wcsicmp(chk + n - 5, L".vst3") == 0) {
				part->AddCommand(9014, LL14(
					L"VST2に戻す", L"Return to VST2", L"Revenir au VST2", L"Torna al VST2", L"Volver a VST2",
					L"VST2로 되돌리기", L"回到 VST2", L"العودة إلى VST2", L"Вернуться на VST2", L"Zurück zu VST2",
					L"Voltar ao VST2", L"Terug naar VST2", L"Wróć do VST2", L"VST2'ye dön"),
					LL14(L"このパートの音源を VST3 から設定済みの VST2 音源へ戻します", L"Switch this part back from VST3 to the configured VST2 synth",
						L"Revenir au VST2 configuré", L"Torna al VST2", L"Volver a VST2", L"VST3에서 기본 VST2로 복귀", L"从 VST3 切换回默认 VST2", L"العودة إلى VST2", L"Вернуть этот канал с VST3 на VST2", L"Von VST3 auf VST2 zurückschalten", L"Voltar ao VST2", L"Terug naar VST2", L"Powrót do VST2", L"VST2'ye geri dön"));
			}
		}
		part->AddCommand(9011, LL14(
			L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…",
			L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…",
			L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…", L"Exc / RPN / SysEx…"),
			LL14(L"GS/XG 音源の詳細パラメータ（ピッチベンド幅・リバーブ・SysEx等）を設定します", L"Insert GS/XG Exclusive, RPN (pitch bend range etc.), or SysEx messages",
				L"Paramètres GS/XG RPN / SysEx", L"Parametri GS/XG RPN / SysEx", L"Parámetros GS/XG RPN / SysEx", L"GS/XG 상세 파라미터(RPN/SysEx) 설정", L"插入 GS/XG 专属参数、RPN 或 SysEx", L"إعدادات RPN و SysEx", L"Вставить команды RPN / SysEx", L"GS/XG RPN / SysEx einfügen", L"Inserir RPN / SysEx", L"RPN / SysEx invoegen", L"Wstaw RPN / SysEx", L"RPN / SysEx ekle"));
		part->AddCommand(9012, LL14(
			L"Insert FX（VSTエフェクト）…", L"Insert FX (VST effect)…", L"Insert FX…", L"Insert FX…", L"Insert FX…",
			L"Insert FX…", L"Insert FX…", L"Insert FX…", L"Insert FX…", L"Insert FX…",
			L"Insert FX…", L"Insert FX…", L"Insert FX…", L"Insert FX…"),
			LL14(L"このパートにリバーブやディストーションなどの VST エフェクトを挿します", L"Attach VST audio effects (reverb, EQ, distortion, etc.) to this part",
				L"Ajouter des effets VST à cette partie", L"Aggiungi effetti VST", L"Añadir efectos VST", L"이 파트에 VST 이펙트 추가", L"为该声部添加 VST 效果器", L"إضافة مؤثرات VST", L"Добавить VST-эффекты к партии", L"VST-Effekte für diesen Part einbinden", L"Adicionar efeitos VST", L"VST-effecten toevoegen", L"Dodaj efekty VST", L"VST efektleri ekle"));
		CCustomPopupMenu* mark = menu.AddSubMenu(LL14(
			L"マーク", L"Marks", L"Marques", L"Segni", L"Marcas",
			L"마크", L"标记", L"علامات", L"Знаки", L"Zeichen",
			L"Marcas", L"Markeringen", L"Znaki", L"İşaretler"),
			LL14(L"繰り返し記号（|: :|）・サスティンペダル・ジャンプ記号（Q/J）を置きます", L"Insert repeat loops, sustain pedal, and Q/J jump marks",
				L"Boucles, pédale et marques de saut Q/J", L"Loop, pedale e segni Q/J", L"Bucles, pedal y marcas Q/J", L"반복·페달·점프(Q/J) 마크 삽입", L"插入反复记号、踏板和 Q/J 跳转标记", L"إدراج علامات التكرار والدواسة", L"Вставить знаки повтора, педали и Q/J", L"Wiederholungen, Pedal & Sprungmarken", L"Loops, pedal e marcas Q/J", L"Herhalingen, pedaal en Q/J", L"Pętle, pedał i znaki Q/J", L"Döngü, pedal ve Q/J işaretleri"));
		mark->AddCommand(9020, LL14(
			L"ループ開始 (|:n)…", L"Loop start (|:n)…", L"Début de boucle (|:n)…", L"Inizio loop (|:n)…", L"Inicio de bucle (|:n)…",
			L"루프 시작 (|:n)…", L"循环开始 (|:n)…", L"بداية الحلقة (|:n)…", L"Начало цикла (|:n)…", L"Schleifenstart (|:n)…",
			L"Início do loop (|:n)…", L"Lusbegin (|:n)…", L"Początek pętli (|:n)…", L"Döngü başlangıcı (|:n)…"),
			LL14(L"楽譜内の繰り返し開始記号 |: を置き、繰り返し回数を指定します", L"Place repeat loop start |: with repeat count",
				L"Placer début de répétition |:", L"Inserisci inizio ripetizione |:", L"Colocar inicio de repetición |:", L"악보 반복 시작 기호 |: 배치", L"放置反复开始记号 |:", L"بداية التكرار |:", L"Поставить начало повтора |:", L"Wiederholungsanfang |: setzen", L"Início de repetição |:", L"Herhalingsbegin |:", L"Początek powtórzenia |:", L"Tekrar başlangıcı |:"));
		mark->AddCommand(9021, LL14(
			L"ループ終了 (:|)", L"Loop end (:|)", L"Fin de boucle (:|)", L"Fine loop (:|)", L"Fin de bucle (:|)",
			L"루프 끝 (:|)", L"循环结束 (:|)", L"نهاية الحلقة (:|)", L"Конец цикла (:|)", L"Schleifenende (:|)",
			L"Fim do loop (:|)", L"Luseinde (:|)", L"Koniec pętli (:|)", L"Döngü sonu (:|)"),
			LL14(L"楽譜内の繰り返し終了記号 :| を置きます（|: と対になります）", L"Place repeat loop end :| (pairs with |:)",
				L"Placer fin de répétition :|", L"Inserisci fine ripetizione :|", L"Colocar fin de repetición :|", L"악보 반복 끝 기호 :| 배치", L"放置反复结束记号 :|", L"نهاية التكرار :|", L"Поставить конец повтора :|", L"Wiederholungsende :| setzen", L"Fim de repetição :|", L"Herhalingseinde :|", L"Koniec powtórzenia :|", L"Tekrar sonu :|"));
		mark->AddCommand(9027, LL14(
			L"ペダルON (Ped.)", L"Pedal ON (Ped.)", L"Pédale ON (Ped.)", L"Pedale ON (Ped.)", L"Pedal ON (Ped.)",
			L"페달 ON (Ped.)", L"踏板开 (Ped.)", L"بدّال تشغيل (Ped.)", L"Педаль ВКЛ (Ped.)", L"Pedal EIN (Ped.)",
			L"Pedal ON (Ped.)", L"Pedaal AAN (Ped.)", L"Pedał WŁ. (Ped.)", L"Pedal AÇIK (Ped.)"),
			LL14(L"ピアノのサスティンペダルを踏み込み、音を響かせ続けます（CC64=127）", L"Press sustain pedal to hold notes (CC64=127)",
				L"Enfoncer la pédale de sustain (CC64=127)", L"Premi pedale sustain (CC64=127)", L"Pisar pedal sustain (CC64=127)", L"서스테인 페달 밟기 (CC64=127)", L"踩下延音踏板（CC64=127）", L"ضغط دواسة الاستدامة", L"Нажать педаль сустейна (CC64=127)", L"Haltepedal drücken (CC64=127)", L"Pressionar pedal sustain", L"Sustainpedaal indrukken", L"Naciśnij pedał sustain", L"Sustain pedalına bas"));
		mark->AddCommand(9028, LL14(
			L"ペダルOFF (＊)", L"Pedal OFF (＊)", L"Pédale OFF", L"Pedale OFF", L"Pedal OFF",
			L"페달 OFF", L"踏板OFF", L"دواسة OFF", L"Педаль OFF", L"Pedal OFF",
			L"Pedal OFF", L"Pedaal OFF", L"Pedał OFF", L"Pedal OFF"),
			LL14(L"サスティンペダルを離して残響を止めます（CC64=0）", L"Release sustain pedal (CC64=0)",
				L"Relâcher la pédale de sustain (CC64=0)", L"Rilascia pedale sustain (CC64=0)", L"Soltar pedal sustain (CC64=0)", L"서스테인 페달 떼기 (CC64=0)", L"松开延音踏板（CC64=0）", L"رفع دواسة الاستدامة", L"Отпустить педаль сустейна (CC64=0)", L"Haltepedal loslassen (CC64=0)", L"Soltar pedal sustain", L"Sustainpedaal loslaten", L"Zwolnij pedał sustain", L"Sustain pedalını bırak"));
		if (markEv >= 0 && markEv < m_doc.evCount && m_doc.ev[markEv].kind == SC_EV_FM_LOOP_START) {
			mark->AddCommand(9029, LL14(
				L"ループ回数を変更…", L"Change loop count…", L"Changer le nombre…", L"Cambia ripetizioni…", L"Cambiar repeticiones…",
				L"루프 횟수 변경…", L"更改循环次数…", L"تغيير العدد…", L"Изменить число…", L"Wiederholungen ändern…",
				L"Alterar contagem…", L"Herhalingen wijzigen…", L"Zmień liczbę…", L"Tekrar sayısını değiştir…"),
				LL14(L"この繰り返し記号 |: の再生回数を変更します", L"Edit repeat count of this |: loop mark",
					L"Modifier le nombre de répétitions", L"Modifica numero ripetizioni", L"Editar número de repeticiones", L"이 루프의 반복 횟수 수정", L"修改此反复记号的次数", L"تغيير عدد التكرار", L"Изменить число повторов", L"Wiederholungszahl ändern", L"Alterar número de repetições", L"Herhalingsaantal wijzigen", L"Zmień liczbę powtórzeń", L"Tekrar sayısını düzenle"));
		}
		mark->AddCommand(9022, LL14(
			L"Qマーク（ジャンプ着地）", L"Q mark (jump land)", L"Marque Q (atterrissage)", L"Segno Q (atterraggio)", L"Marca Q (aterrizaje)",
			L"Q 마크 (점프 착지)", L"Q标记（跳转着陆）", L"علامة Q", L"Метка Q", L"Q-Marke (Sprungziel)",
			L"Marca Q (pouso)", L"Q-markering", L"Znacznik Q", L"Q işareti"),
			LL14(L"ゲームBGMの無限ループ戻り先（Q位置）を設定します", L"Set BGM loop return point (Q target for J jump)",
				L"Point de retour de boucle BGM (Q)", L"Punto di ritorno loop BGM (Q)", L"Punto de retorno de bucle BGM (Q)", L"무한 루프 돌아올 위치(Q) 지정", L"设置 BGM 循环返回点（Q）", L"نقطة عودة الحلقة Q", L"Точка возврата цикла BGM (Q)", L"Rücksprungziel für Endlosschleife (Q)", L"Ponto de retorno de loop (Q)", L"Terugkeerpunt lus (Q)", L"Punkt powrotu pętli (Q)", L"Döngü dönüş noktası (Q)"));
		mark->AddCommand(9023, LL14(
			L"Jジャンプ", L"J jump", L"Saut J", L"Salto J", L"Salto J",
			L"J 점프", L"J跳转", L"قفزة J", L"Прыжок J", L"J-Sprung",
			L"Salto J", L"J-sprong", L"Skok J", L"J atlayışı"),
			LL14(L"ここへ到達したら Q マークへ戻ってループ再生し続けます", L"Jump back to Q mark when playback reaches this point",
				L"Revenir à la marque Q ici", L"Torna al segno Q qui", L"Volver a la marca Q aquí", L"여기 도달 시 Q 마크로 점프", L"播放到此处时跳回 Q 标记循环", L"العودة إلى Q هنا", L"Переход обратно к метке Q", L"Hier zur Q-Marke zurückspringen", L"Voltar para a marca Q aqui", L"Terugspringen naar Q", L"Skocz z powrotem do Q", L"Burada Q işaretine dön"));
		CCustomPopupMenu* notate = menu.AddSubMenu(LL14(
			L"記譜", L"Notation", L"Notation", L"Notazione", L"Notación",
			L"기보", L"记谱", L"تدوين", L"Нотация", L"Notation",
			L"Notação", L"Notatie", L"Notacja", L"Yazım"),
			LL14(L"符尾の向き・ビーム・スラー・強弱記号・調号・拍子を整えます", L"Adjust stem direction, beams, slurs, dynamics, key signature, and meter",
				L"Hampes, ligatures, liaisons, nuances, armure", L"Gambi, travature, legature, dinamiche", L"Plicas, barras, ligaduras, matices", L"음표 기둥·슬러·강약·조표·박자 설정", L"调整符干、连线、渐强渐弱、调号与拍号", L"ضبط التدوين الموسيقي", L"Штили, лиги, динамика, тональность, размер", L"Hälse, Balken, Bögen, Dynamik, Takt", L"Hastes, ligaduras, dinâmica e compasso", L"Stokken, bogen, dynamiek en maat", L"Ogonki, łuki, dynamika i metrum", L"Gövde, bağ, dinamik ve ölçü"));
		notate->AddCommand(9030, LL14(L"符尾↑", L"Stem up", L"Hampe haut", L"Gambo su", L"Plica arriba", L"부호↑", L"符干上", L"ساق أعلى", L"Штиль ↑", L"Hals oben", L"Haste ↑", L"Stok omhoog", L"Ogon ↑", L"Gövde ↑"),
			LL14(L"選択中の音符の棒（符尾）を上向きにします", L"Force selected note stems upward", L"Hampes vers le haut", L"Gambi verso l'alto", L"Plicas hacia arriba", L"선택 음표 기둥을 위로", L"将选中音符的符干朝上", L"توجيه الساق لأعلى", L"Направить штили вверх", L"Notenhälse nach oben", L"Hastes para cima", L"Stokken omhoog", L"Ogonki w górę", L"Gövdeleri yukarı al"));
		notate->AddCommand(9031, LL14(L"符尾↓", L"Stem down", L"Hampe bas", L"Gambo giù", L"Plica abajo", L"부호↓", L"符干下", L"ساق أسفل", L"Штиль ↓", L"Hals unten", L"Haste ↓", L"Stok omlaag", L"Ogon ↓", L"Gövde ↓"),
			LL14(L"選択中の音符の棒（符尾）を下向きにします", L"Force selected note stems downward", L"Hampes vers le bas", L"Gambi verso il basso", L"Plicas hacia abajo", L"선택 음표 기둥을 아래로", L"将选中音符的符干朝下", L"توجيه الساق لأسفل", L"Направить штили вниз", L"Notenhälse nach unten", L"Hastes para baixo", L"Stokken omlaag", L"Ogonki w dół", L"Gövdeleri aşağı al"));
		notate->AddCommand(9032, LL14(L"ビーム切断", L"Break beam", L"Couper ligature", L"Spezza travatura", L"Romper barra", L"빔 끊기", L"断开符杠", L"قطع العارضة", L"Разорвать вязь", L"Balken trennen", L"Quebrar barra", L"Balk breken", L"Przerwij belkę", L"Kirişi kes"),
			LL14(L"8分・16分音符をつなぐ横線（連桁）をここで切り離します", L"Split beamed 8th/16th notes at the selected note", L"Séparer les croches liées", L"Spezza collegamento crome", L"Separar corcheas unidas", L"이어진 8/16분음표 묶음 끊기", L"在此处断开连音符杠", L"فصل العارضة", L"Разорвать ребро вязки", L"Balkengruppe trennen", L"Separar feixe", L"Waardestreep splitsen", L"Rozdziel belkowanie", L"Kiriş grubunu böl"));
		notate->AddCommand(9033, LL14(L"スラー開始", L"Slur start", L"Début liaison", L"Inizio legatura", L"Inicio ligadura", L"슬러 시작", L"连线开始", L"بداية الربط", L"Начало лиги", L"Bogen Anfang", L"Início ligadura", L"Boog start", L"Początek łuku", L"Bağ başlangıç"),
			LL14(L"滑らかに繋げて演奏するスラー記号の開始点を置きます", L"Place slur start marking at this position", L"Début de liaison d'expression", L"Inizio legatura espressiva", L"Inicio de ligadura", L"슬러(이음줄) 시작 배치", L"放置连线开始记号", L"بداية القوس", L"Начало фразировочной лиги", L"Legatobogen beginnen", L"Início da ligadura", L"Start legatoboog", L"Początek łuku legato", L"Bağ başlangıcı koy"));
		notate->AddCommand(9034, LL14(L"スラー終了", L"Slur end", L"Fin liaison", L"Fine legatura", L"Fin ligadura", L"슬러 끝", L"连线结束", L"نهاية الربط", L"Конец лиги", L"Bogen Ende", L"Fim ligadura", L"Boog einde", L"Koniec łuku", L"Bağ sonu"),
			LL14(L"スラー記号の終了点を置きます", L"Place slur end marking at this position", L"Fin de liaison d'expression", L"Fine legatura espressiva", L"Fin de ligadura", L"슬러(이음줄) 끝 배치", L"放置连线结束记号", L"نهاية القوس", L"Конец фразировочной лиги", L"Legatobogen beenden", L"Fim da ligadura", L"Einde legatoboog", L"Koniec łuku legato", L"Bağ sonu koy"));
		notate->AddCommand(9035, LL14(L"クレッシェンド", L"Crescendo", L"Crescendo", L"Crescendo", L"Crescendo", L"크레셴도", L"渐强", L"cresc", L"Крещендо", L"Crescendo", L"Crescendo", L"Crescendo", L"Crescendo", L"Crescendo"),
			LL14(L"だんだん強くする記号（cresc.）を置きます", L"Insert crescendo (<) hairpin mark", L"Insérer un crescendo", L"Inserisci crescendo", L"Insertar crescendo", L"점점 세게(cresc.) 기호 배치", L"放置渐强记号", L"علامة تصاعد الصوت", L"Вставить крещендо", L"Crescendo einfügen", L"Inserir crescendo", L"Crescendo invoegen", L"Wstaw crescendo", L"Crescendo ekle"));
		notate->AddCommand(9036, LL14(L"デクレッシェンド", L"Diminuendo", L"Diminuendo", L"Diminuendo", L"Diminuendo", L"디미누엔도", L"渐弱", L"dim", L"Диминуэндо", L"Diminuendo", L"Diminuendo", L"Diminuendo", L"Diminuendo", L"Diminuendo"),
			LL14(L"だんだん弱くする記号（dim.）を置きます", L"Insert diminuendo (>) hairpin mark", L"Insérer un diminuendo", L"Inserisci diminuendo", L"Insertar diminuendo", L"점점 여리게(dim.) 기호 배치", L"放置渐弱记号", L"علامة خفوت الصوت", L"Вставить диминуэндо", L"Diminuendo einfügen", L"Inserir diminuendo", L"Diminuendo invoegen", L"Wstaw diminuendo", L"Diminuendo ekle"));
		notate->AddCommand(9037, LL14(L"調号…", L"Key signature…", L"Armature…", L"Armatura…", L"Armadura…", L"조표…", L"调号…", L"دليل…", L"Тональность…", L"Vorzeichen…", L"Armadura…", L"Toonsoort…", L"Tonacja…", L"Armatür…"),
			LL14(L"この位置以降の調号（ハ長調・ト長調など♯/♭の数）を設定します", L"Set key signature from this bar onward", L"Définir l'armure", L"Imposta armatura", L"Fijar armadura", L"이 위치부터 조표 설정", L"设置此处的调号", L"تعيين دليل المقام", L"Задать тональность", L"Vorzeichen setzen", L"Definir armadura", L"Toonsoort instellen", L"Ustaw tonację", L"Armatür ayarla"));
		notate->AddCommand(9040, LL14(L"拍子・移調…", L"Meter / transpose…", L"Mesure / transposition…", L"Misura / trasposizione…", L"Compás / transposición…",
			L"박자·이조…", L"拍号·移调…", L"إيقاع / نقل…", L"Размер / трансп.…", L"Takt / Transponieren…", L"Compasso / transpor…", L"Maat / transp.…", L"Metrum / transp.…", L"Ölçü / transp.…"),
			LL14(L"拍子（4/4・3/4・6/8等）や曲の移調を開いて設定します", L"Open layout palette to change meter or transpose notes", L"Changer la mesure ou transposer", L"Cambia misura o trasponi", L"Cambiar compás o transponer", L"박자 변경 및 이조 설정", L"修改拍号或进行移调", L"تغيير الإيقاع أو النقل", L"Изменить размер или транспонировать", L"Taktart ändern oder transponieren", L"Alterar compasso ou transpor", L"Maat wijzigen of transponeren", L"Zmień metrum lub transponuj", L"Ölçü veya transpoze ayarla"));
		CCustomPopupMenu* rec = menu.AddSubMenu(LL14(
			L"録音", L"Record", L"Enregistrement", L"Registrazione", L"Grabación",
			L"녹음", L"录音", L"تسجيل", L"Запись", L"Aufnahme",
			L"Gravação", L"Opname", L"Nagrywanie", L"Kayıt"),
			LL14(L"MIDIキーボード録音時のメトロノーム・クオンタイズ・強弱カーブ設定", L"MIDI keyboard recording settings: metronome, quantize, velocity curve",
				L"Réglages d'enregistrement MIDI", L"Impostazioni registrazione MIDI", L"Ajustes de grabación MIDI", L"MIDI 녹음 메트로놈·양자화·벨로시티 설정", L"MIDI 录音节拍器、量化与力度曲线设置", L"إعدادات تسجيل MIDI", L"Настройки записи MIDI", L"MIDI-Aufnahme-Optionen", L"Opções de gravação MIDI", L"MIDI-opname-instellingen", L"Ustawienia nagrywania MIDI", L"MIDI kayıt ayarları"));
		rec->AddCheck(9050, LL14(L"メトロノーム", L"Metronome", L"Métronome", L"Metronomo", L"Metrónomo", L"메트로놈", L"节拍器", L"مترونوم", L"Метроном", L"Metronom", L"Metrônomo", L"Metronoom", L"Metronom", L"Metronom"), m_midiIn.metroOn,
			LL14(L"リアルタイム録音中にクリック音を鳴らしてリズムを取りやすくします", L"Play click track during realtime MIDI recording", L"Clic pendant l'enregistrement", L"Click durante la registrazione", L"Clic durante la grabación", L"녹음 중 박자 클릭음 재생", L"实时录音时播放节拍器滴答声", L"تشغيل صوت المترونوم", L"Щелчки метронома при записи", L"Klick bei Aufnahme abspielen", L"Clique durante gravação", L"Klik tijdens opname", L"Klik podczas nagrywania", L"Kayıtta metronom çal"));
		rec->AddCheck(9051, LL14(L"オーバーダブ", L"Overdub", L"Overdub", L"Overdub", L"Overdub", L"오버더빙", L"叠加录音", L"تسجيل فوق", L"Овердаб", L"Overdub", L"Overdub", L"Overdub", L"Overdub", L"Overdub"), m_midiIn.overdub,
			LL14(L"既存の音符を消さずに上から新しい演奏を重ね録りします", L"Layer newly recorded notes on top of existing notes", L"Superposer sans effacer", L"Sovraincidi senza cancellare", L"Grabar encima sin borrar", L"기존 음표를 지우지 않고 덧녹음", L"不清除旧音符直接叠加录制", L"تسجيل فوق النغمات الموجودة", L"Записывать поверх существующих нот", L"Über bestehende Noten aufnehmen", L"Gravar por cima", L"Over bestaande noten opnemen", L"Nagrywaj na istniejących nutach", L"Mevcut notaların üstüne kaydet"));
		rec->AddCheck(9052, LL14(L"クオンタイズOFF", L"Quant OFF", L"Quant OFF", L"Quant OFF", L"Cuant OFF", L"양자화 OFF", L"量化关", L"كمية OFF", L"Квант OFF", L"Quant AUS", L"Quant OFF", L"Quant UIT", L"Kwant OFF", L"Quant KAPALI"), m_midiIn.quant == SC_QUANT_OFF,
			LL14(L"弾いた通りのタイミングでそのまま録音します（補正なし）", L"Record exact timing with no grid snapping", L"Enregistrer sans correction", L"Registra senza quantizzazione", L"Grabar sin cuantización", L"타이밍 보정 없이 그대로 녹음", L"不校正节奏按原样录制", L"بدون تصحيح توقيت", L"Без выравнивания по сетке", L"Ohne Rasterkorrektur aufnehmen", L"Sem quantização", L"Zonder kwantisatie", L"Bez kwantyzacji", L"Zaman düzeltme kapalı"));
		rec->AddCheck(9053, LL14(L"クオンタイズ弱", L"Quant Weak", L"Quant faible", L"Quant debole", L"Cuant suave", L"양자화 약", L"量化弱", L"كمية ضعيفة", L"Квант слаб.", L"Quant schwach", L"Quant fraco", L"Quant zwak", L"Kwant słaby", L"Quant zayıf"), m_midiIn.quant == SC_QUANT_WEAK,
			LL14(L"人間味を残しつつ少しだけ拍のグリッドへ寄せます", L"Gently pull recorded notes partway toward the grid", L"Correction légère", L"Correzione leggera", L"Corrección suave", L"자연스러움을 유지하며 약하게 보정", L"轻度对齐网格保留演奏感", L"محاذاة خفيفة", L"Мягкое выравнивание по сетке", L"Leicht zum Raster ziehen", L"Quantização suave", L"Lichte kwantisatie", L"Słaba kwantyzacja", L"Hafif zaman düzeltme"));
		rec->AddCheck(9054, LL14(L"クオンタイズ強", L"Quant Strong", L"Quant fort", L"Quant forte", L"Cuant fuerte", L"양자화 강", L"量化强", L"كمية قوية", L"Квант сильн.", L"Quant stark", L"Quant forte", L"Quant sterk", L"Kwant silny", L"Quant güçlü"), m_midiIn.quant == SC_QUANT_STRONG,
			LL14(L"録音した音符をきっちり拍のグリッドに揃えます", L"Snap recorded notes tightly onto the beat grid", L"Alignement strict sur la grille", L"Allineamento preciso", L"Ajuste exacto a la rejilla", L"박자 격자에 정확히 맞춤", L"严格对齐节拍网格", L"محاذاة دقيقة للشبكة", L"Точная привязка к сетке", L"Exakt am Raster ausrichten", L"Quantização forte", L"Sterke kwantisatie", L"Silna kwantyzacja", L"Tam ızgara hizalama"));
		rec->AddCheck(9055, LL14(L"スイング", L"Quant Swing", L"Swing", L"Swing", L"Swing", L"스윙", L"摇摆", L"سوينغ", L"Свинг", L"Swing", L"Swing", L"Swing", L"Swing", L"Swing"), m_midiIn.quant == SC_QUANT_SWING,
			LL14(L"ジャズやシャッフル風に跳ねたリズムへ揃えます", L"Quantize with a swung/shuffled groove", L"Quantification swing", L"Quantizzazione swing", L"Cuantización swing", L"스윙 리듬으로 보정", L"按摇摆律动对齐", L"إيقاع سوينغ", L"Выравнивание со свингом", L"Mit Swing-Groove quantisieren", L"Quantização swing", L"Swing-kwantisatie", L"Kwantyzacja swing", L"Swing ritmine hizala"));
		rec->AddCheck(9056, LL14(L"ベロシティ線形", L"Vel Linear", L"Vel linéaire", L"Vel lineare", L"Vel lineal", L"벨로시티 선형", L"力度线性", L"سرعة خطية", L"Ве. линейн.", L"Vel linear", L"Vel linear", L"Vel lineair", L"Vel liniowa", L"Vel doğrusal"), m_midiIn.velCurve == SC_VEL_LINEAR,
			LL14(L"鍵盤を弾いた強さをそのまま録音します", L"Record keyboard velocity as played", L"Vélocité telle que jouée", L"Velocity lineare", L"Velocidad tal como se toca", L"건반 세기 그대로 기록", L"按实际弹奏力度录制", L"تسجيل السرعة كما هي", L"Линейная кривая велосити", L"Anschlagstärke unverändert", L"Velocidade linear", L"Lineaire aanslag", L"Liniowa dynamika", L"Doğrusal şiddet"));
		rec->AddCheck(9057, LL14(L"ベロシティ軟", L"Vel Soft", L"Vel douce", L"Vel morbida", L"Vel suave", L"벨로시티 소프트", L"力度柔和", L"سرعة ناعمة", L"Vel мягк.", L"Vel weich", L"Vel suave", L"Vel zacht", L"Vel miękka", L"Vel yumuşak"), m_midiIn.velCurve == SC_VEL_SOFT,
			LL14(L"弱く弾いても音が出やすい柔らかい強弱カーブにします", L"Soft velocity curve — easier to reach comfortable volume", L"Courbe douce", L"Curva morbida", L"Curva suave", L"부드러운 벨로시티 커브", L"柔和力度曲线", L"منحنى سرعة ناعم", L"Мягкая кривая велосити", L"Weiche Anschlagskurve", L"Curva suave", L"Zachte aanslagcurve", L"Miękka krzywa dynamiki", L"Yumuşak şiddet eğrisi"));
		rec->AddCheck(9058, LL14(L"ベロシティ固定", L"Vel Fixed", L"Vel fixe", L"Vel fissa", L"Vel fija", L"벨로시티 고정", L"力度固定", L"سرعة ثابتة", L"Vel фикс.", L"Vel fest", L"Vel fixa", L"Vel vast", L"Vel stała", L"Vel sabit"), m_midiIn.velCurve == SC_VEL_FIXED,
			LL14(L"弾く強さに関係なく一定の音量で揃えて録音します", L"Record every note at a fixed uniform velocity", L"Vélocité fixe", L"Velocity fissa", L"Velocidad fija", L"일정한 세기로 고정 녹음", L"以固定统一力度录制", L"سرعة ثابتة", L"Фиксированная велосити", L"Feste Anschlagstärke", L"Velocidade fixa", L"Vaste aanslagsterkte", L"Stała głośność", L"Sabit şiddet"));
		notate->AddCheck(9039, LL14(L"グリッド強調", L"Grid emphasis", L"Grille", L"Griglia", L"Cuadrícula", L"그리드 강조", L"网格强调", L"شبكة", L"Сетка", L"Raster", L"Grade", L"Raster", L"Siatka", L"Izgara"), m_ui.gridEmph,
			LL14(L"拍の縦線をくっきり表示して音符の位置を見やすくします", L"Draw clearer beat grid lines on the staff", L"Afficher les lignes de temps plus nettement", L"Evidenzia la griglia dei battiti", L"Resaltar la cuadrícula", L"박자 세로선 강조 표시", L"加粗显示节拍网格线", L"توضيح خطوط الشبكة", L"Подчеркнуть сетку долей", L"Taktraster hervorheben", L"Destacar grade de batidas", L"Maatgrid benadrukken", L"Podkreśl siatkę taktów", L"Izgara çizgilerini belirginleştir"));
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
				else if (e.kind == SC_EV_PEDAL_ON)
					lab.Format(L"%s Ped.", del);
				else if (e.kind == SC_EV_PEDAL_OFF)
					lab.Format(L"%s ＊", del);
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
				menu.AddCommand(9100 + di, lab, LL14(L"この位置に置かれた記号を削除します", L"Delete this mark at the clicked position", L"Supprimer cette marque", L"Elimina questo segno", L"Eliminar esta marca", L"이 마크를 삭제합니다", L"删除此处的标记", L"حذف هذه العلامة", L"Удалить эту метку", L"Dieses Zeichen löschen", L"Apagar esta marca", L"Deze markering verwijderen", L"Usuń ten znak", L"Bu işareti sil"));
			}
			menu.AddCommand(9120, LL14(
			L"重なっているマークをすべて削除", L"Delete all overlapping marks", L"Supprimer toutes les marques superposées", L"Elimina tutti i segni sovrapposti", L"Borrar todas las marcas superpuestas",
			L"겹친 마크 모두 삭제", L"删除所有重叠标记", L"حذف كل العلامات المتداخلة", L"Удалить все совпадающие знаки", L"Alle überlappenden Zeichen löschen",
			L"Apagar todas as marcas sobrepostas", L"Alle overlappende markeringen wissen", L"Usuń wszystkie nachodzące znaki", L"Çakışan tüm işaretleri sil"),
			LL14(L"この位置に重なって置かれている記号をすべて一括削除します", L"Remove every mark stacked at this tick", L"Tout supprimer ici", L"Elimina tutti i segni qui", L"Borrar todas las marcas aquí", L"겹친 마크를 한 번에 삭제", L"一次性删除此处全部重叠标记", L"حذف جميع العلامات هنا", L"Удалить все знаки в этой точке", L"Alle Zeichen an dieser Stelle entfernen", L"Remover todas as marcas aqui", L"Alle markeringen hier verwijderen", L"Usuń wszystkie znaki w tym miejscu", L"Buradaki tüm işaretleri sil"));
		} else if (markEv >= 0) {
			menu.AddCommand(9024, LL14(
				L"このマークを削除", L"Delete this mark", L"Supprimer cette marque", L"Elimina questo segno", L"Eliminar esta marca",
				L"이 마크 삭제", L"删除此标记", L"حذف هذه العلامة", L"Удалить метку", L"Marke löschen",
				L"Excluir esta marca", L"Markering verwijderen", L"Usuń znacznik", L"Bu işareti sil"),
				LL14(L"右クリックしたマークを削除します", L"Remove the clicked mark", L"Supprimer la marque", L"Elimina il segno", L"Borrar la marca", L"클릭한 마크 삭제", L"删除点击的标记", L"حذف العلامة", L"Удалить метку", L"Markierung entfernen", L"Remover marca", L"Markering verwijderen", L"Usuń znak", L"İşareti sil"));
		}
		part->AddSeparator();
		part->AddCommand(9001, m_ui.mute[tr]
			? CString(LL14(L"ミュート解除", L"Unmute", L"Réactiver", L"Riattiva", L"Activar", L"음소거 해제", L"取消静音", L"إلغاء كتم", L"Включить звук", L"Stummschaltung aus", L"Ativar som", L"Dempen uit", L"Włącz dźwięk", L"Sessizi aç"))
			: CString(LL14(L"ミュート", L"Mute", L"Muet", L"Muto", L"Silenciar", L"음소거", L"静音", L"كتم", L"Выкл. звук", L"Stumm", L"Mudo", L"Dempen", L"Wycisz", L"Sessiz")),
			LL14(L"このパートの音を一時的に消音／復活させます", L"Mute or unmute this part during playback", L"Couper ou réactiver cette partie", L"Silenzia o riattiva questa parte", L"Silenciar o activar esta parte", L"이 파트를 음소거/해제", L"静音或恢复该声部", L"كتم أو تشغيل هذا الجزء", L"Отключить или включить звук партии", L"Diesen Part stumm/aktiv schalten", L"Silenciar ou ativar parte", L"Partij dempen of activeren", L"Wycisz lub włącz partię", L"Bu partiyi sessize al/aç"));
		part->AddCommand(9002, m_ui.solo[tr]
			? CString(LL14(L"ソロ解除", L"Unsolo", L"Désolo", L"Togli solo", L"Quitar solo", L"솔로 해제", L"取消独奏", L"إلغاء منفرد", L"Снять соло", L"Solo aus", L"Tirar solo", L"Solo uit", L"Wyłącz solo", L"Soloyu kapat"))
			: CString(LL14(L"ソロ", L"Solo", L"Solo", L"Solo", L"Solo", L"솔로", L"独奏", L"منفرد", L"Соло", L"Solo", L"Solo", L"Solo", L"Solo", L"Solo")),
			LL14(L"このパートだけを単独で聴きます（他のパートを消音）", L"Listen to this part alone", L"Écouter cette partie seule", L"Ascolta solo questa parte", L"Escuchar solo esta parte", L"이 파트만 단독 재생", L"仅独奏该声部", L"سماع هذا الجزء وحده", L"Слушать только эту партию", L"Nur diesen Part hören", L"Ouvir apenas esta parte", L"Alleen deze partij horen", L"Słuchaj tylko tej partii", L"Sadece bu partiyi dinle"));
		if (VstLivePartIsLoaded(tr + 1)) {
			part->AddCommand(9003, LL14(
				L"VST詳細…", L"VST details…", L"Détails VST…", L"Dettagli VST…", L"Detalles VST…",
				L"VST 상세…", L"VST详情…", L"تفاصيل VST…", L"Сведения VST…", L"VST-Details…",
				L"Detalhes VST…", L"VST-details…", L"Szczegóły VST…", L"VST ayrıntıları…"),
				LL14(L"このパートに読み込まれている VST 音源の設定画面を開きます", L"Open the loaded VST synth editor window for this part", L"Ouvrir l'éditeur VST", L"Apri editor VST", L"Abrir editor VST", L"VST 음원 설정 창 열기", L"打开该声部的 VST 音源界面", L"فتح نافذة VST", L"Открыть окно VST-плагина", L"VST-Fenster öffnen", L"Abrir editor VST", L"VST-editor openen", L"Otwórz edytor VST", L"VST penceresini aç"));
		}
		part->AddCommand(9004, m_ui.visible[tr]
			? CString(LL14(L"パートを無効（譜面から外す）", L"Disable part (hide from score)", L"Désactiver la partie", L"Disattiva parte", L"Desactivar parte", L"Disable part", L"禁用声部", L"Disable part", L"Отключить парту", L"Part deaktivieren", L"Desativar parte", L"Part uitschakelen", L"Wyłącz part", L"Parti devre dışı"))
			: CString(LL14(L"パートを有効（譜面に表示）", L"Enable part (show on score)", L"Activer la partie", L"Attiva parte", L"Activar parte", L"Enable part", L"启用声部", L"Enable part", L"Включить парту", L"Part aktivieren", L"Ativar parte", L"Part inschakelen", L"Włącz part", L"Parti etkinleştir")),
			LL14(L"このパートを五線譜の表示対象に含めるか切り替えます", L"Show or hide this part on the score", L"Afficher/masquer cette partie", L"Mostra/nascondi parte", L"Mostrar/ocultar parte", L"악보에서 이 파트 표시/숨김", L"在五线谱中显示或隐藏该声部", L"إظهار أو إخفاء الجزء", L"Показать или скрыть партию на партитуре", L"Part in der Partitur zeigen/verbergen", L"Mostrar/ocultar parte", L"Partij tonen/verbergen", L"Pokaż/ukryj partię", L"Partiyi göster/gizle"));
		part->AddCommand(9071, m_ui.folded[tr]
			? CString(LL14(L"このチャンネルを開く", L"Expand this channel", L"Déplier ce canal", L"Espandi questo canale", L"Expandir este canal", L"이 채널 펼치기", L"展开此通道", L"توسيع القناة", L"Развернуть канал", L"Kanal aufklappen", L"Expandir este canal", L"Kanaal uitklappen", L"Rozwiń kanał", L"Kanalı aç"))
			: CString(LL14(L"このチャンネルを畳む", L"Collapse this channel", L"Replier ce canal", L"Comprimi questo canale", L"Plegar este canal", L"이 채널 접기", L"折叠此通道", L"طي القناة", L"Свернуть канал", L"Kanal einklappen", L"Recolher este canal", L"Kanaal inklappen", L"Zwiń kanał", L"Kanalı kapat")),
			LL14(L"五線と音色・制御・バンドをまとめて畳み、名前だけ残します。音は鳴ります", L"Collapse the staff and every lane to the name. Playback stays", L"Replier la portée. La lecture continue", L"Comprimi il rigo. La riproduzione resta", L"Plegar el pentagrama. El sonido sigue", L"보표와 레인을 접습니다. 재생은 유지", L"收起谱表和各行。播放保留", L"طي المدرج. التشغيل يبقى", L"Свернуть стан. Звук остаётся", L"Notensystem einklappen. Wiedergabe bleibt", L"Recolher a pauta. O som continua", L"Notenbalk inklappen. Geluid blijft", L"Zwiń pięciolinię. Dźwięk zostaje", L"Porteyi kapat. Ses sürer"));
		part->AddCommand(9072, LL14(L"音符のないチャンネルを畳む", L"Collapse channels with no notes", L"Replier les canaux sans notes", L"Comprimi i canali senza note", L"Plegar canales sin notas", L"음 없는 채널 접기", L"折叠没有音符的通道", L"طي القنوات بلا نغمات", L"Свернуть каналы без нот", L"Kanäle ohne Noten einklappen", L"Recolher canais sem notas", L"Kanalen zonder noten inklappen", L"Zwiń kanały bez nut", L"Notasız kanalları kapat"),
			LL14(L"音符が無いチャンネルだけを名前一行にします", L"Fold only channels that contain no notes", L"Replier seulement les canaux vides", L"Solo i canali senza note", L"Solo canales sin notas", L"음이 없는 채널만 접기", L"只折叠没有音符的通道", L"القنوات الفارغة فقط", L"Только каналы без нот", L"Nur Kanäle ohne Noten", L"Só canais sem notas", L"Alleen kanalen zonder noten", L"Tylko kanały bez nut", L"Yalnızca notasız kanallar"));
		part->AddCommand(9073, LL14(L"すべてのチャンネルを開く", L"Expand every channel", L"Déplier tous les canaux", L"Espandi tutti i canali", L"Expandir todos los canales", L"모든 채널 펼치기", L"展开全部通道", L"توسيع كل القنوات", L"Развернуть все каналы", L"Alle Kanäle aufklappen", L"Expandir todos os canais", L"Alle kanalen uitklappen", L"Rozwiń wszystkie kanały", L"Tüm kanalları aç"),
			LL14(L"畳んであるチャンネルをすべて五線まで開きます", L"Open every collapsed channel back to its staff", L"Tout déplier", L"Espandi tutto", L"Expandir todo", L"모두 펼치기", L"全部展开", L"توسيع الكل", L"Развернуть всё", L"Alles aufklappen", L"Expandir tudo", L"Alles uitklappen", L"Rozwiń wszystko", L"Tümünü aç"));
		part->AddCommand(9074, LL14(L"1・2・3・4・10 だけ開く", L"Show channels 1, 2, 3, 4 and 10", L"Afficher 1, 2, 3, 4 et 10", L"Mostra 1, 2, 3, 4 e 10", L"Mostrar 1, 2, 3, 4 y 10", L"1, 2, 3, 4, 10만 펼치기", L"只展开 1、2、3、4、10", L"إظهار 1 و2 و3 و4 و10", L"Показать 1, 2, 3, 4 и 10", L"1, 2, 3, 4 und 10 zeigen", L"Mostrar 1, 2, 3, 4 e 10", L"Toon 1, 2, 3, 4 en 10", L"Pokaż 1, 2, 3, 4 i 10", L"1, 2, 3, 4 ve 10'u göster"),
			LL14(L"よく使うチャンネルだけ五線を出し、ほかは名前一行に畳みます", L"Open the usual channels and collapse the rest to a name", L"Ouvrir les canaux usuels", L"Apri i canali usuali", L"Abrir los canales habituales", L"자주 쓰는 채널만 펼치기", L"只展开常用通道", L"القنوات المعتادة فقط", L"Только обычные каналы", L"Nur die üblichen Kanäle", L"Só os canais habituais", L"Alleen de gewone kanalen", L"Tylko zwykłe kanały", L"Yalnızca olağan kanallar"));
		part->AddSeparator();
		part->AddCommand(9005,
			m_ui.clefAuto[tr] ? L"譜表: 自動→ト音"
			: (m_ui.clef[tr] == 0 ? L"譜表: ト音→ヘ音"
			: (m_ui.clef[tr] == 1 ? L"譜表: ヘ音→大譜表"
			: (m_ui.clef[tr] == 2 ? L"譜表: 大譜表→ドラム"
			: L"譜表: ドラム→自動"))),
			LL14(L"このパートの五線譜表示（自動 / ト音 / ヘ音 / 大譜表 / ドラム）を順送りします", L"Cycle clef style for this part: Auto / Treble / Bass / Grand / Drum",
				L"Changer le type de clé de cette partie", L"Cambia chiave della parte", L"Cambiar clave de esta parte", L"이 파트의 보표(자동/높은/낮은/대보표/드럼) 전환", L"切换该声部的谱号样式", L"تغيير مفتاح المدرج", L"Переключить ключ партии", L"Schlüssel für diesen Part wechseln", L"Alternar clave da parte", L"Sleutel van partij wisselen", L"Zmień klucz partii", L"Parti anahtarını değiştir"));
		if (ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, tr, 0)) {
			part->AddCommand(9013, LL14(
				L"メロディパートにする（リズム解除）", L"Make melodic (clear rhythm)", L"Partie mélodique (ôter rythme)", L"Parti melodica (togli ritmo)", L"Parte melódica (quitar ritmo)",
				L"멜로디 파트로 (리듬 해제)", L"改为旋律（解除节奏）", L"جزء لحني (إلغاء الإيقاع)", L"Мелодическая партия (снять ритм)", L"Melodisch (Rhythmus aus)",
				L"Parte melódica (tirar ritmo)", L"Melodisch (ritme uit)", L"Partia melodyczna (wyłącz rytm)", L"Melodik parti (ritmi kapat)"),
				LL14(L"ドラム設定を解除して通常のメロディ楽器パートに戻します", L"Switch from drum kit back to a melodic instrument part",
					L"Revenir en partie mélodique", L"Torna a parte melodica", L"Volver a parte melódica", L"일반 멜로디 파트로 되돌림", L"解除鼓组改回普通旋律声部", L"تحويل لجزء لحني", L"Вернуть мелодический режим", L"Zurück zu Melodie-Part", L"Voltar a parte melódica", L"Terug naar melodisch", L"Zmień na partię melodyczną", L"Melodik partiye çevir"));
		} else {
			part->AddCommand(9013, LL14(
				L"ドラムパートにする（GS/XGリズム）", L"Make drum part (GS/XG rhythm)", L"Partie batterie (rythme GS/XG)", L"Parti batteria (ritmo GS/XG)", L"Parte batería (ritmo GS/XG)",
				L"드럼 파트로 (GS/XG 리듬)", L"改为鼓组（GS/XG节奏）", L"جزء طبول (إيقاع GS/XG)", L"Ударная партия (ритм GS/XG)", L"Drum-Part (GS/XG-Rhythmus)",
				L"Parte bateria (ritmo GS/XG)", L"Drum-partij (GS/XG-ritme)", L"Partia perkusji (rytm GS/XG)", L"Davul parti (GS/XG ritim)"),
				LL14(L"このチャンネルをドラムキット専用パート（GS/XGリズム）にします", L"Configure this channel as a GS/XG drum kit part",
					L"Passer ce canal en batterie GS/XG", L"Imposta canale come batteria", L"Convertir en parte de batería", L"이 채널을 드럼 파트로 설정", L"将该声部设为 GS/XG 鼓组", L"تحويل إلى جزء طبول", L"Сделать канал ударным (GS/XG)", L"Diesen Kanal als Drum-Part nutzen", L"Definir como bateria", L"Als drumpartij instellen", L"Ustaw jako perkusję", L"Davul partisi yap"));
		}
		part->AddCommand(9007, LL14(
			L"全トラックを大譜表に", L"All tracks → grand staff", L"Toutes les pistes → grande portée", L"Tutte le tracce → pentagramma grande", L"Todas las pistas → gran pentagrama",
			L"모든 트랙 → 대보표", L"全部轨道→大谱表", L"كل المسارات → مدرج كبير", L"Все дорожки → большой стан", L"Alle Spuren → Akkolade",
			L"Todas as faixas → pauta grande", L"Alle tracks → groot notenbalk", L"Wszystkie ścieżki → wielka pięciolinia", L"Tüm parçalar → büyük porte"),
			LL14(L"全パートをピアノ用の2段譜（大譜表）表示に揃えます", L"Switch every track to grand staff (treble + bass)", L"Toutes les pistes en grande portée", L"Tutte in pentagramma grande", L"Todas en gran pentagrama", L"모든 트랙을 대보표로 표시", L"全部声部改为钢琴大谱表", L"الكل إلى مدرج كبير", L"Все партии в большой нотоносец", L"Alle Spuren als Akkolade", L"Todas em pauta grande", L"Alle sporen op groot notenbalk", L"Wszystkie jako wielka pięciolinia", L"Tümünü büyük porteye al"));
		part->AddCommand(9008, LL14(
			L"全トラックをト音に", L"All tracks → treble", L"Toutes les pistes → clé de sol", L"Tutte le tracce → chiave di violino", L"Todas las pistas → clave de sol",
			L"모든 트랙 → 높은음자리", L"全部轨道→高音谱号", L"كل المسارات → مفتاح صول", L"Все дорожки → скрипичный ключ", L"Alle Spuren → Violinschlüssel",
			L"Todas as faixas → clave de sol", L"Alle tracks → vioolsleutel", L"Wszystkie ścieżki → klucz wiolinowy", L"Tüm parçalar → sol anahtarı"),
			LL14(L"全パートを1段のト音記号譜表に揃えます", L"Switch every track to treble clef", L"Toutes les pistes en clé de sol", L"Tutte in chiave di sol", L"Todas en clave de sol", L"모든 트랙을 높은음자리표로", L"全部声部改为高音谱号", L"الكل إلى مفتاح صول", L"Все партии в скрипичный ключ", L"Alle Spuren im Violinschlüssel", L"Todas em clave de sol", L"Alle sporen in vioolsleutel", L"Wszystkie w kluczu wiolinowym", L"Tümünü sol anahtarına al"));
		part->AddCommand(9009, LL14(
			L"全トラックをドラム(キット)に", L"All tracks → drum/kit", L"Toutes les pistes → batterie", L"Tutte le tracce → batteria", L"Todas las pistas → batería",
			L"모든 트랙 → 드럼/키트", L"全部轨道→鼓组", L"كل المسارات → طبول", L"Все дорожки → ударные", L"Alle Spuren → Drum/Kit",
			L"Todas as faixas → bateria", L"Alle tracks → drum/kit", L"Wszystkie ścieżki → perkusja", L"Tüm parçalar → davul/kit"),
			LL14(L"全パートをドラム譜表表示にします", L"Switch every track to drum clef view", L"Toutes les pistes en batterie", L"Tutte in batteria", L"Todas en batería", L"모든 트랙을 드럼 보표로", L"全部声部改为鼓谱视图", L"الكل إلى طبول", L"Все партии в вид ударных", L"Alle Spuren als Drum-Ansicht", L"Todas em bateria", L"Alle sporen als drum", L"Wszystkie jako perkusja", L"Tümünü davul görünümüne al"));
		menu.AddSeparator();
	}
	menu.AddCommand(9130, LL14(
		L"装飾音・ストラム（じゃらん／前打音／グリッサンド）…", L"Ornaments & Strum (Grace / Gliss / Roll)…", L"Ornements & Strum…", L"Abbellimenti & Strum…", L"Adornos y Strum…",
		L"장식음·스트럼 (전타음/글리산도)…", L"装饰音与扫弦（前打音/滑音/颤音）…", L"زخرفة وسترام…", L"Украшения и струм…", L"Verzierungen & Strum…",
		L"Ornamentos e Strum…", L"Versieringen & Strum…", L"Ozdobniki i Strum…", L"Süslemeler ve Strum…"),
		LL14(L"単音・和音・選択範囲に、じゃらん・前打音・複前打音・グリッサンド・モルデント・トリル・ターンを適用します", L"Apply strum, grace notes, glissando, mordent, trill, turn, or chord roll to selected notes",
			L"Appliquer strum, appoggiature, glissando, trille…", L"Applica strum, acciaccatura, glissando, trillo…", L"Aplicar strum, apoyatura, glissando, trino…", L"단음/화음/선택 범위에 스트럼·전타음·글리산도·트릴 적용", L"对单音、和弦或选区应用扫弦、前打音、滑音、波音或颤音", L"تطبيق السترام والزخرفة والجليساندو", L"Применить струм, форшлаги, глиссандо или трель", L"Strum, Vorschlag, Glissando, Triller anwenden", L"Aplicar strum, apojatura, glissando ou trinado", L"Strum, voorslag, glissando of triller toepassen", L"Zastosuj strum, przednutkę, glissando lub tryl", L"Strum, çarpma, glissando veya tril uygula"));
	menu.AddCommand(9006, LL14(
		L"選択モード（鉛筆解除）", L"Select mode (exit pencil)", L"Mode sélection", L"Modalità selezione", L"Modo selección",
		L"Select mode", L"选择模式", L"Select mode", L"Select mode", L"Auswahlmodus", L"Modo selecao", L"Selectiemodus", L"Tryb zaznaczania", L"Secim modu"),
		LL14(L"音符入力（鉛筆）を終了して選択ツールへ切り替えます", L"Leave pencil mode and switch to the Select tool",
			L"Revenir à l'outil sélection", L"Torna allo strumento selezione", L"Volver a la herramienta selección", L"연필 모드를 끝내고 선택 도구로 전환", L"退出音符输入切回选择工具", L"العودة لأداة التحديد", L"Перейти в режим выбора", L"Zum Auswahlwerkzeug wechseln", L"Voltar ao modo seleção", L"Naar selectiegereedschap", L"Przejdź do zaznaczania", L"Seçim moduna geç"));
	if (m_ui.selRangeValid || m_ui.nSel > 0 || m_ui.selEv >= 0) {
		menu.AddCommand(9060, LL14(
			L"範囲に空白を挿入（後ろずらし）\tCtrl+Shift+I", L"Insert blank in range (shift later)\tCtrl+Shift+I", L"Insérer vide (décaler)\tCtrl+Shift+I", L"Inserisci vuoto (sposta)\tCtrl+Shift+I", L"Insertar vacío (desplazar)\tCtrl+Shift+I",
			L"범위에 빈 구간 삽입 (뒤로 밀기)\tCtrl+Shift+I", L"在范围内插入空白（后移）\tCtrl+Shift+I", L"إدراج فراغ\tCtrl+Shift+I", L"Вставить пустоту\tCtrl+Shift+I", L"Leerraum einfügen (nach rechts)\tCtrl+Shift+I",
			L"Inserir vazio (deslocar)\tCtrl+Shift+I", L"Leeg invoegen (opschuiven)\tCtrl+Shift+I", L"Wstaw pustkę (przesuń)\tCtrl+Shift+I", L"Boş ekle (kaydır)\tCtrl+Shift+I"),
			LL14(L"選択した長さぶんの空白を挿入し、それ以降の音符を後ろへずらします", L"Insert empty space of the selected length and push following notes right",
				L"Insérer un espace vide et décaler la suite", L"Inserisci spazio e sposta il resto", L"Insertar espacio y desplazar el resto", L"선택한 길이만큼 빈 공간을 넣고 뒤 음표를 밉니다", L"插入选区长度的空白并将后续音符后移", L"إدراج فراغ وإزاحة ما بعده", L"Вставить паузу и сдвинуть остальные ноты", L"Leerraum einfügen und Rest verschieben", L"Inserir espaço e deslocar", L"Ruimte invoegen en opschuiven", L"Wstaw przerwę i przesuń resztę", L"Boşluk ekle ve sonrasını kaydır"));
	}
	menu.AddSeparator();
	CCustomPopupMenu* ioMenu = menu.AddSubMenu(LL14(
		L"ファイル・表示", L"File & View", L"Fichier & Vue", L"File e Vista", L"Archivo y Vista",
		L"파일·표시", L"文件与视图", L"ملف وعرض", L"Файл и вид", L"Datei & Ansicht",
		L"Arquivo e Visão", L"Bestand & Beeld", L"Plik i Widok", L"Dosya ve Görünüm"),
		LL14(L"全32ch表示・音声書き出し・標準MIDIファイル(.mid)の読み込み/書き出し", L"Show all 32ch, audio export, and standard MIDI (.mid) import/export",
			L"Afficher 32ch, export audio, import/export MIDI", L"Mostra 32ch, esporta audio, MIDI", L"Ver 32ch, exportar audio, MIDI", L"32ch 표시·오디오 내보내기·표준 MIDI 입출력", L"全32通道显示、音频导出与标准 MIDI 导入导出", L"عرض 32 قناة وتصدير الصوت و MIDI", L"Все 32ch, экспорт аудио и MIDI", L"Alle 32ch, Audio- & MIDI-Export", L"32ch, exportar áudio e MIDI", L"32ch, audio- en MIDI-export", L"32ch, eksport audio i MIDI", L"32ch, ses ve MIDI dışa aktarma"));
	ioMenu->AddCommand(IDC_SASAMI_MIDI_SHOWALL, LL14(
		L"MIDI1-32をすべて表示", L"Show all MIDI 1-32", L"Afficher MIDI 1-32", L"Mostra MIDI 1-32", L"Mostrar MIDI 1-32",
		L"Show MIDI 1-32", L"显示全部MIDI1-32", L"Show MIDI 1-32", L"Show MIDI 1-32", L"Alle MIDI 1-32", L"Mostrar MIDI 1-32", L"Toon MIDI 1-32", L"Pokaż MIDI 1-32", L"MIDI 1-32 tumu"),
		LL14(L"隠れているチャンネルも含めて MIDI 1〜32 をすべて譜面に表示します", L"Display all 32 MIDI channels on the staff",
			L"Afficher tous les 32 canaux MIDI", L"Mostra tutti i 32 canali", L"Mostrar los 32 canales", L"숨겨진 채널까지 모두 표시", L"显示全部 32 个 MIDI 通道", L"إظهار كل القنوات", L"Показать все 32 канала", L"Alle 32 MIDI-Kanäle anzeigen", L"Mostrar todos os 32 canais", L"Alle 32 kanalen tonen", L"Pokaż wszystkie 32 kanały", L"32 kanalın tümünü göster"));
	ioMenu->AddSeparator();
	ioMenu->AddCommand(IDC_SASAMI_MIDI_EXPORT, LL14(
		L"音声書き出し…", L"Audio export...", L"Export audio...", L"Esporta audio...", L"Exportar audio...",
		L"오디오 내보내기...", L"导出音频...", L"تصدير صوت...", L"Экспорт аудио...", L"Audio exportieren...", L"Exportar audio...", L"Audio exporteren...", L"Eksport audio...", L"Ses dışa aktar..."),
		LL14(L"この曲を WAV / MP3 / FLAC 等の音声ファイルとして保存します", L"Render and export the song as an audio file",
			L"Exporter en WAV/MP3/FLAC", L"Esporta come file audio", L"Exportar como audio", L"WAV/MP3 등 오디오 파일로 저장", L"渲染并导出为音频文件", L"تصدير كملف صوتي", L"Сохранить как аудиофайл", L"Als Audiodatei speichern", L"Exportar como áudio", L"Opslaan als audio", L"Zapisz jako audio", L"Ses dosyası olarak kaydet"));
	ioMenu->AddCommand(9087, LL14(
		L"標準MIDIから取り込む…", L"Import standard MIDI…", L"Importer un MIDI standard…", L"Importa MIDI standard…", L"Importar MIDI estándar…",
		L"표준 MIDI 가져오기…", L"导入标准MIDI…", L"استيراد MIDI قياسي…", L"Импорт стандартного MIDI…", L"Standard-MIDI importieren…",
		L"Importar MIDI padrão…", L"Standaard-MIDI importeren…", L"Importuj standardowe MIDI…", L"Standart MIDI içe aktar…"),
		LL14(L"一般的な .mid（標準MIDIファイル）をこの譜面へ読み込みます", L"Load a standard .mid file into the score",
			L"Importer un fichier .mid standard", L"Importa file .mid standard", L"Importar archivo .mid estándar", L"표준 .mid 파일을 악보로 불러옵니다", L"将标准 .mid 文件导入到谱面", L"استيراد ملف .mid قياسي", L"Загрузить стандартный .mid файл", L"Standard-.mid-Datei laden", L"Importar arquivo .mid", L"Standaard .mid importeren", L"Importuj plik .mid", L"Standart .mid dosyası yükle"));
	ioMenu->AddCommand(9088, LL14(
		L"標準MIDIに書き出す…", L"Export standard MIDI…", L"Exporter MIDI standard…", L"Esporta MIDI standard…", L"Exportar MIDI estándar…",
		L"표준 MIDI로 내보내기…", L"导出标准MIDI…", L"تصدير MIDI قياسي…", L"Экспорт стандартного MIDI…", L"Standard-MIDI exportieren…",
		L"Exportar MIDI padrão…", L"Standaard-MIDI exporteren…", L"Eksportuj standardowe MIDI…", L"Standart MIDI dışa aktar…"),
		LL14(L"他のDAWでも開ける標準MIDI(.mid)を書き出します。最長トラックに J があるときはループ回数を指定できます",
			L"Export standard .mid file. If the longest track has J, choose loop count; otherwise one pass without loop markers",
			L"Exporter en .mid standard (boucles si J présent)",
			L"Esporta .mid standard (cicli se presente J)",
			L"Exportar .mid estándar (bucles si hay J)",
			L"표준 .mid 파일로 내보냅니다 (J가 있으면 반복 횟수 지정)",
			L"导出标准 .mid 文件（最长轨有 J 时可指定循环次数）",
			L"تصدير ملف .mid قياسي",
			L"Экспорт стандартного .mid (с выбором повторов при наличии J)",
			L"Standard-.mid exportieren (Wiederholungen wenn J vorhanden)",
			L"Exportar .mid padrão",
			L"Standaard .mid exporteren",
			L"Eksportuj standardowy plik .mid",
			L"Standart .mid dışa aktar"));
	menu.AddCommand(IDC_SASAMI_MIDI_HELP, LL14(
		L"ヘルプ", L"Help", L"Aide", L"Guida", L"Ayuda",
		L"Help", L"帮助", L"Help", L"Help", L"Hilfe", L"Ajuda", L"Help", L"Pomoc", L"Yardim"),
		LL14(L"譜面の操作方法・ショートカット・コマンド一覧を開きます", L"Open score user guide, shortcuts, and command reference",
			L"Ouvrir l'aide et les raccourcis", L"Apri guida e scorciatoie", L"Abrir ayuda y atajos", L"악보 사용법과 단축키 도움말 열기", L"打开操作指南与快捷键说明", L"فتح دليل الاستخدام", L"Открыть справку и горячие клавиши", L"Hilfe und Tastenkürzel öffnen", L"Abrir ajuda e atalhos", L"Help en sneltoetsen openen", L"Otwórz pomoc i skróty", L"Yardım ve kısayolları aç"));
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
	if (cmd == 9090) {
		CString empty;
		if (m_edBar.GetSafeHwnd()) m_edBar.SetWindowText(L"");
		OnBnClickedBarGo();
		return;
	}
	auto afterMark = [&](uint8_t kind) {
		m_ui.visible[tr] = 1;
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		RefreshStrip();
		PushDocToText();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)tr, kind);
		if (!m_ui.markStack && !still)
			st.Format(L"MIDI %d mark removed @ tick %u", tr + 1, (unsigned)atTick);
		else
			st.Format(L"MIDI %d mark @ tick %u", tr + 1, (unsigned)atTick);
		m_status.SetWindowText(st);
	};
	if (tr >= 0 && cmd == 9010) {
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[tr] = 1;
		m_ui.markerTick = atTick;
		OpenVstForPart(tr + 1);
	}
	else if (tr >= 0 && cmd == 9014) {
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[tr] = 1;
		if (ScVstReturnPartToVst2(this, tr + 1, &m_doc.bind)) {
			wchar_t path[520];
			path[0] = 0;
			if (!VstLivePartGetPath(tr + 1, path, 520) || !path[0])
				wcsncpy_s(path, m_doc.bind.vstPath[tr], _TRUNCATE);
			if (path[0])
				ScMidiSetVstLabel(&m_ui, tr, path);
			else
				ScMidiSetVstLabel(&m_ui, tr, NULL);
			m_doc.bind.isMpw3 = 1;
			RefreshProgLabels();
			PushDocToText();
			InvalidateRect(m_trackRc, FALSE);
		}
	}
	else if (tr >= 0 && cmd == 9011) {
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[tr] = 1;
		m_ui.markerTick = atTick;
		CSasamiExcRpnDlg::OpenOwned(this, &m_doc, tr, atTick);
		m_status.SetWindowText(LL14(L"Exc/RPN: マーカー位置に SysEx・RPN・NRPN を挿入。", L"Exc/RPN: insert SysEx/RPN/NRPN at marker.", L"Exc/RPN : insérer SysEx/RPN/NRPN au marqueur.", L"Exc/RPN: inserisci SysEx/RPN/NRPN sul marcatore.", L"Exc/RPN: insertar SysEx/RPN/NRPN en el marcador.", L"Exc/RPN: 마커에 SysEx/RPN/NRPN 삽입.", L"Exc/RPN：在标记处插入 SysEx/RPN/NRPN。", L"Exc/RPN: إدراج SysEx/RPN/NRPN عند العلامة.", L"Exc/RPN: вставка SysEx/RPN/NRPN на маркере.", L"Exc/RPN: SysEx/RPN/NRPN an Markierung einfügen.", L"Exc/RPN: inserir SysEx/RPN/NRPN no marcador.", L"Exc/RPN: SysEx/RPN/NRPN bij markering invoegen.", L"Exc/RPN: wstaw SysEx/RPN/NRPN na znaczniku.", L"Exc/RPN: işaretçide SysEx/RPN/NRPN ekle."));
	}
	else if (tr >= 0 && cmd == 9012) {
		m_curCh = tr;
		if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
		m_ui.visible[tr] = 1;
		SyncFxBindsToLive();
		CSasamiInsertFxDlg::OpenOwned(this, &m_doc, tr + 1);
		m_status.SetWindowText(LL14(L"Insert FX: VST エフェクトを選び、ノブ調整、Bypass/Editor。", L"Insert FX: pick VST effect, tweak knobs, Bypass/Editor.", L"Insert FX : choisir un effet VST, régler, Bypass/Éditeur.", L"Insert FX: scegli effetto VST, regola, Bypass/Editor.", L"Insert FX: elige efecto VST, ajusta, Bypass/Editor.", L"Insert FX: VST 이펙트 선택, 노브 조정, Bypass/Editor.", L"Insert FX：选择 VST 效果、调旋钮、Bypass/Editor。", L"Insert FX: اختر تأثير VST، اضبط، Bypass/Editor.", L"Insert FX: выберите эффект VST, крутите, Bypass/Editor.", L"Insert FX: VST-Effekt wählen, Drehregler, Bypass/Editor.", L"Insert FX: escolha efeito VST, ajuste, Bypass/Editor.", L"Insert FX: kies VST-effect, draai knoppen, Bypass/Editor.", L"Insert FX: wybierz efekt VST, pokrętła, Bypass/Editor.", L"Insert FX: VST efekti seç, düğmeleri ayarla, Bypass/Editor."));
	}
	else if (tr >= 0 && cmd == 9020) {
		if (!m_ui.markStack
			&& ScMarkKindExists(m_doc.ev, m_doc.evCount, atTick, (uint8_t)tr, SC_EV_FM_LOOP_START)) {
			if (ScMidiAddLoopStart(&m_doc, atTick, tr, 2, 0)) afterMark(SC_EV_FM_LOOP_START);
		} else {
			int n = 2;
			if (CSasamiSimpleInputDlg::AskNumber(this, L"ループ開始 |:",
				L"繰り返し回数 (1–99)", 2, 1, 99, &n) == IDOK) {
				if (ScMidiAddLoopStart(&m_doc, atTick, tr, n, m_ui.markStack)) afterMark(SC_EV_FM_LOOP_START);
			}
		}
	}
	else if (tr >= 0 && cmd == 9021) {
		if (ScMidiAddLoopEnd(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_FM_LOOP_END);
	}
	else if (tr >= 0 && cmd == 9027) {
		if (ScMidiAddPedalOn(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_PEDAL_ON);
	}
	else if (tr >= 0 && cmd == 9028) {
		if (ScMidiAddPedalOff(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_PEDAL_OFF);
	}
	else if (cmd == 9029 && markEv >= 0 && markEv < m_doc.evCount
		&& m_doc.ev[markEv].kind == SC_EV_FM_LOOP_START) {
		int n = m_doc.ev[markEv].a ? (int)m_doc.ev[markEv].a : 2;
		if (CSasamiSimpleInputDlg::AskNumber(this, L"ループ回数",
			L"繰り返し回数 (1–99)", n, 1, 99, &n) == IDOK) {
			m_doc.ev[markEv].a = (uint8_t)n;
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
	}
	else if (tr >= 0 && cmd == 9022) {
		if (ScMidiAddJumpMark(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_JUMP_MARK);
	}
	else if (tr >= 0 && cmd == 9023) {
		if (ScMidiAddJump(&m_doc, atTick, tr, m_ui.markStack)) afterMark(SC_EV_FM_JUMP);
	}
	else if (cmd == 9024 && markEv >= 0 && markEv < m_doc.evCount) {
		for (int j = markEv; j + 1 < m_doc.evCount; j++)
			m_doc.ev[j] = m_doc.ev[j + 1];
		m_doc.evCount--;
		if (m_ui.selEv == markEv) m_ui.selEv = -1;
		else if (m_ui.selEv > markEv) m_ui.selEv--;
		RefreshStrip();
		PushDocToText();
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
			RefreshStrip();
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
	}
	else if (cmd == 9120 && delN > 0) {
		/* Delete outer indices first so shifts don't invalidate. */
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
		RefreshStrip();
		PushDocToText();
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
	else if (tr >= 0 && cmd == 9001) {
		m_ui.mute[tr] ^= 1;
		ApplyMuteSoloToLive();
		InvalidateRect(m_trackRc, FALSE);
	}
	else if (tr >= 0 && cmd == 9002) { m_ui.solo[tr] ^= 1; ApplyMuteSoloToLive(); InvalidateRect(m_trackRc, FALSE); }
	else if (tr >= 0 && cmd == 9003) {
		if (ScVstShowPartMenu(this, tr + 1, point, &m_doc.bind)) {
			RefreshProgLabels();
			InvalidateRect(m_trackRc, FALSE);
		}
	}
	else if (tr >= 0 && cmd == 9004) {
		m_ui.visible[tr] = m_ui.visible[tr] ? 0 : 1;
		savedata.sasamiMidiPartMask = ScStaffPackPartMask(&m_ui);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (tr >= 0 && cmd == 9071) {
		ScStaffToggleFold(&m_ui, tr, -1);
		if (!m_ui.folded[tr]) m_ui.visible[tr] = 1;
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
		savedata.sasamiMidiPartMask = ScStaffPackPartMask(&m_ui);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (tr >= 0 && cmd == 9005) {
		CycleClefTrack(tr);
	}
	else if (tr >= 0 && cmd == 9013) {
		const int cur = ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, tr, 0);
		SetPartDrum(tr, cur ? 0 : 1);
	}
	else if (cmd == 9007 || cmd == 9008 || cmd == 9009) {
		const int c = (cmd == 9009) ? 3 : ((cmd == 9007) ? 2 : 0);
		HistPush();
		for (int i = 0; i < m_ui.trackCount; i++) {
			m_ui.clefAuto[i] = 0;
			m_ui.clef[i] = c;
			ScMidiAddClef(&m_doc, 0, i, c);
		}
		ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		PushDocToText();
	}
	else if (cmd == 9030 || cmd == 9031 || cmd == 9032) {
		HistPush();
		for (int i = 0; i < m_doc.evCount; i++) {
			int sel = 0;
			if (m_ui.nSel > 0) { for (int s = 0; s < m_ui.nSel; s++) if (m_ui.selList[s] == i) sel = 1; }
			else if (m_ui.selEv == i) sel = 1;
			if (!sel || m_doc.ev[i].kind != SC_EV_NOTE) continue;
			if (cmd == 9030) m_doc.ev[i].flags = (uint8_t)((m_doc.ev[i].flags & ~SC_EF_STEM_MASK) | SC_EF_STEM_UP);
			else if (cmd == 9031) m_doc.ev[i].flags = (uint8_t)((m_doc.ev[i].flags & ~SC_EF_STEM_MASK) | SC_EF_STEM_DOWN);
			else m_doc.ev[i].flags |= SC_EF_BEAM_BREAK;
		}
		PushDocToText();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9033 || cmd == 9034) {
		HistPush();
		const uint8_t kind = (cmd == 9033) ? SC_EV_SLUR_START : SC_EV_SLUR_END;
		ScToggleOrAddMark(m_doc.ev, &m_doc.evCount, m_ui.markerTick, (uint8_t)m_curCh,
			kind, 0, 0, 0, 0, m_ui.markStack);
		PushDocToText();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, m_ui.markerTick, (uint8_t)m_curCh, kind);
		if (!m_ui.markStack && !still)
			st.Format(L"Slur mark removed @ tick %u", (unsigned)m_ui.markerTick);
		else
			st.Format(L"Slur mark @ tick %u", (unsigned)m_ui.markerTick);
		m_status.SetWindowText(st);
	}
	else if (cmd == 9035 || cmd == 9036) {
		HistPush();
		const uint8_t kind = (cmd == 9035) ? SC_EV_CRESC : SC_EV_DIM;
		const uint16_t span = (uint16_t)(m_ui.placeDur > 0 ? m_ui.placeDur * 4 : SC_PPQN * 2);
		ScToggleOrAddMark(m_doc.ev, &m_doc.evCount, m_ui.markerTick, (uint8_t)m_curCh,
			kind, 0, 0, 0, span, m_ui.markStack);
		PushDocToText();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		const int still = ScMarkKindExists(m_doc.ev, m_doc.evCount, m_ui.markerTick, (uint8_t)m_curCh, kind);
		if (!m_ui.markStack && !still)
			st.Format(L"Dyn mark removed @ tick %u", (unsigned)m_ui.markerTick);
		else
			st.Format(L"Dyn mark @ tick %u", (unsigned)m_ui.markerTick);
		m_status.SetWindowText(st);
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
	else if (cmd == 9038) {
		/* Record options already expanded as check items below — keep for legacy id */
	}
	else if (cmd == 9039) {
		m_ui.gridEmph ^= 1;
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9050) m_midiIn.metroOn ^= 1;
	else if (cmd == 9051) m_midiIn.overdub ^= 1;
	else if (cmd == 9052) m_midiIn.quant = SC_QUANT_OFF;
	else if (cmd == 9053) m_midiIn.quant = SC_QUANT_WEAK;
	else if (cmd == 9054) m_midiIn.quant = SC_QUANT_STRONG;
	else if (cmd == 9055) m_midiIn.quant = SC_QUANT_SWING;
	else if (cmd == 9056) m_midiIn.velCurve = SC_VEL_LINEAR;
	else if (cmd == 9057) m_midiIn.velCurve = SC_VEL_SOFT;
	else if (cmd == 9058) { m_midiIn.velCurve = SC_VEL_FIXED; m_midiIn.velFixed = 100; }
	else if (cmd == 9006) {
		m_ui.tool = SC_TOOL_SELECT;
		m_ui.hoverValid = 0;
		UpdateNoteCursor();
		InvalidateRect(m_bodyRc, FALSE);
	}
	else if (cmd == 9130) {
		if (m_ui.nSel < 1 && m_ui.selRangeValid && m_ui.selRangeT1 > m_ui.selRangeT0) {
			ScStaffSelClear(&m_ui);
			for (int i = 0; i < m_doc.evCount && m_ui.nSel < SC_SEL_MAX; i++) {
				const ScEvent& e = m_doc.ev[i];
				if (e.kind == SC_EV_NOTE && e.tick >= m_ui.selRangeT0 && e.tick < m_ui.selRangeT1)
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
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(
				L"範囲に空白を挿入（後ろずらし）", L"Inserted blank (shifted later events)", L"Espace inséré", L"Inserito vuoto", L"Espacio insertado",
				L"빈 구간 삽입", L"已插入空白", L"أدرج فراغ", L"Вставлена пустота", L"Leerraum eingefügt", L"Vazio inserido", L"Leeg ingevoegd", L"Wstawiono pustkę", L"Boş eklendi"));
		}
	}
	else if (cmd) PostMessage(WM_COMMAND, cmd);
}

void CSasamiMidiScoreDlg::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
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
		if (ScTransposeSelected(m_doc.ev, m_doc.evCount, &m_ui, semis)) {
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"選択を移調", L"Transpose selection", L"Transposer sélection", L"Trasponi selezione", L"Transponer selección", L"선택 이조", L"移调选区", L"نقل التحديد", L"Транспонировать", L"Auswahl transponieren", L"Transpor seleção", L"Selectie transponeren", L"Transponuj zaznaczenie", L"Seçimi transpoze"));
		}
		return;
	}
	if (ctrl && (nChar == VK_LEFT || nChar == VK_RIGHT)) {
		HistPush();
		const int mul = (nChar == VK_RIGHT) ? 2 : 1;
		const int div = (nChar == VK_RIGHT) ? 1 : 2;
		if (ScScaleDurSelected(m_doc.ev, m_doc.evCount, &m_ui, mul, div)) {
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"音価を伸縮", L"Scale duration", L"Échelle durée", L"Scala durata", L"Escalar duración", L"음가 신축", L"缩放时值", L"مقياس المدة", L"Масштаб длительности", L"Dauer skalieren", L"Escalar duração", L"Duur schalen", L"Skaluj czas trwania", L"Süreyi ölçekle"));
		}
		return;
	}
	if (!ctrl && ScStaffTryDurationKey(&m_ui, nChar)) {
		ApplyDurUi();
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
		JumpToTick(0);
		m_status.SetWindowText(LL14(L"マーカー→0 (Home)。Spaceで先頭から再生。", L"Marker → 0 (Home). Space plays from start.", L"Marqueur → 0 (Home).", L"Marcatore → 0 (Home).", L"Marcador → 0 (Home).", L"마커→0 (Home).", L"标记→0 (Home)。", L"علامة → 0.", L"Маркер → 0.", L"Markierung → 0.", L"Marcador → 0.", L"Markering → 0.", L"Znacznik → 0.", L"İşaret → 0."));
		return;
	}
	if (nChar == VK_END && !ctrl) {
		JumpToTick(ScStaffLastContentTick(m_doc.ev, m_doc.evCount));
		return;
	}
	if (!ctrl && (nChar == VK_PRIOR || nChar == VK_OEM_4)) { /* PageUp / [ */
		JumpBar(-1);
		return;
	}
	if (!ctrl && (nChar == VK_NEXT || nChar == VK_OEM_6)) { /* PageDown / ] */
		JumpBar(1);
		return;
	}
	if (ctrl && (nChar == 'G' || nChar == 'g')) {
		OnBnClickedBarGo();
		return;
	}
	if (!ctrl && nChar == VK_TAB) {
		SwitchPart(shift ? -1 : 1);
		return;
	}
	if (!ctrl && (nChar == 'M' || nChar == 'm')) {
		ToggleMuteCur();
		return;
	}
	if (!ctrl && (nChar == 'S' || nChar == 's')) {
		ToggleSoloCur();
		return;
	}
	if (shift && nChar == VK_SPACE) {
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
			PushDocToText();
			SyncQuickBar();
			InvalidateRect(m_bodyRc, FALSE);
			m_status.SetWindowText(LL14(L"選択を削除しました。", L"Deleted selection.", L"Sélection supprimée.", L"Selezione eliminata.", L"Selección eliminada.", L"선택 삭제됨.", L"已删除选区。", L"تم حذف التحديد.", L"Выделение удалено.", L"Auswahl gelöscht.", L"Seleção apagada.", L"Selectie verwijderd.", L"Usunięto zaznaczenie.", L"Seçim silindi."));
		} else {
			m_status.SetWindowText(LL14(L"先に音符/マークを選択（選択ツールまたはチップをクリック→Delete）。または消しゴム。", L"Select a note/mark first (Select or click chip → Delete). Or use Eraser.", L"Sélectionnez d’abord une note/marque (outil Sélection ou puce → Suppr). Ou utilisez la gomme.", L"Seleziona prima una nota/segno (Selezione o chip → Canc). Oppure usa la gomma.", L"Seleccióne primero una nota/marca (Seleccionar o chip → Supr). O use el borrador.", L"먼저 음표/마크 선택(선택 도구 또는 칩→Delete). 또는 지우개.", L"请先选择音符/标记（选择工具或点击芯片→Delete）。或使用橡皮。", L"حدد نغمة/علامة أولاً (أداة التحديد أو الرقاقة → Delete). أو استخدم الممحاة.", L"Сначала выберите ноту/знак (Выбор или чип → Delete). Или ластик.", L"Zuerst Note/Zeichen wählen (Auswahl oder Chip → Entf). Oder Radierer.", L"Selecione primeiro uma nota/marca (Selecionar ou chip → Del). Ou use a borracha.", L"Selecteer eerst een noot/markering (Selecteren of chip → Del). Of gebruik de gum.", L"Najpierw zaznacz nutę/znak (Zaznacz lub chip → Del). Albo użyj gumki.", L"Önce nota/işaret seçin (Seç veya çip → Del). Ya da silgi kullanın."));
		}
		return;
	}
	if (ctrl && (nChar == 'A' || nChar == 'a')) {
		ScStaffSelClear(&m_ui);
		for (int i = 0; i < m_doc.evCount; i++) {
			uint8_t k = m_doc.ev[i].kind;
			if (k == SC_EV_NOTE || k == SC_EV_REST || k == SC_EV_TIE)
				ScStaffSelAdd(&m_ui, i);
		}
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	if (ctrl && (nChar == 'C' || nChar == 'c')) {
		m_clipN = ScStaffSelCopyEx(m_doc.ev, m_doc.evCount, &m_ui, 0, m_clip, SC_CLIP_MAX, &m_clipBase, &m_clipSpan);
		return;
	}
	if (ctrl && (nChar == 'X' || nChar == 'x')) {
		HistPush();
		m_clipN = ScStaffSelCopyEx(m_doc.ev, m_doc.evCount, &m_ui, 0, m_clip, SC_CLIP_MAX, &m_clipBase, &m_clipSpan);
		if (m_clipN > 0 && ScStaffSelDelete(m_doc.ev, &m_doc.evCount, &m_ui)) {
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && shift && (nChar == 'V' || nChar == 'v')) {
		if (m_clipN > 0) {
			HistPush();
			ScStaffSelPasteEx(m_doc.ev, &m_doc.evCount, SC_EV_MAX, &m_ui, 0, m_clip, m_clipN, m_ui.markerTick, m_clipSpan, 1);
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		return;
	}
	if (ctrl && (nChar == 'V' || nChar == 'v')) {
		if (m_clipN > 0) {
			HistPush();
			int insert = m_ui.pasteInsert;
			if (GetKeyState(VK_SHIFT) & 0x8000) insert = 1;
			ScStaffSelPasteEx(m_doc.ev, &m_doc.evCount, SC_EV_MAX, &m_ui, 0, m_clip, m_clipN, m_ui.markerTick, m_clipSpan, insert);
			ScStaffShrinkContentIfNeeded(&m_ui, m_doc.ev, m_doc.evCount);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			RefreshStrip();
			PushDocToText();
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
				PushDocToText();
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
		SyncQuickBar();
		UpdateNoteCursor();
		InvalidateRect(m_bodyRc, FALSE);
		return;
	}
	CCustomBlurDialogExBase::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CSasamiMidiScoreDlg::OnClose()
{
	/* Drop notify first so Host32 SHM close posts cannot hit a dying HWND. */
	VstLiveEditorSetNotifyHwnd(NULL);
	VstLiveEditorOpenCancelPending();
	VstLiveMonitorStop();
	PersistSession();
	PushDocToText();
	KillTimer(kScPreviewTimer);
	KillTimer(9121);
	KillTimer(9122);
	m_ui.previewActive = 0;
	CSasamiNotePropsDlg::CloseOpen();
	CSasamiExcRpnDlg::CloseOpen();
	CSasamiInsertFxDlg::CloseOpen();
	if (CSasamiNotePaletteDlg* pal = CSasamiNotePaletteDlg::Instance())
		pal->DestroyWindow();
	DestroyWindow();
}
void CSasamiMidiScoreDlg::OnDestroy()
{
	ScStaffSetPreviewPump(NULL, this);
	VstLiveEditorSetNotifyHwnd(NULL);
	VstLiveEditorOpenCancelPending();
	KillTimer(kScPreviewTimer);
	KillTimer(kScMetroTimer);
	KillTimer(9121);
	KillTimer(9122);
	m_ui.previewActive = 0;
	ScScoreMidiInShutdown(&m_midiIn);
	ScSoftKeyDetach(this);
	CCustomBlurDialogExBase::OnDestroy();
}
void CSasamiMidiScoreDlg::PostNcDestroy()
{
	if (s_inst == this) s_inst = NULL;
	CCustomBlurDialogExBase::PostNcDestroy();
	delete this;
}

void CSasamiMidiScoreDlg::OnBnClickedText()
{
	PushDocToText();
	CSasamiTextDlg::OpenOwned(this);
}

void CSasamiMidiScoreDlg::HistPush()
{
	ScScoreHistPush(&m_hist, m_doc.ev, m_doc.evCount);
}

void CSasamiMidiScoreDlg::CycleClefTrack(int tr)
{
	if (tr < 0 || tr >= 32) return;
	HistPush();
	m_curCh = tr;
	if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
	if (ScMidiPartIsDrum(m_doc.ev, m_doc.evCount, tr, 0)) {
		m_ui.clefAuto[tr] = 0;
		m_ui.clef[tr] = (m_ui.clef[tr] + 1) % 4;
		ScMidiAddClef(&m_doc, 0, tr, m_ui.clef[tr]);
	} else {
		const int nowAuto = ScStaffCycleClefChip(&m_ui, tr);
		if (nowAuto)
			ScStaffDropKindOnCh(m_doc.ev, &m_doc.evCount, SC_EV_CLEF, tr);
		else
			ScMidiAddClef(&m_doc, 0, tr, m_ui.clef[tr]);
	}
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	InvalidateRect(m_bodyRc, FALSE);
	PushDocToText();
	static const wchar_t* kClefName[] = {
		L"Treble (G)", L"Bass (F)", L"Grand (G+F)", L"Drum/kit (C1=bottom)", L"Auto"
	};
	const int idx = m_ui.clefAuto[tr] ? 4 : (m_ui.clef[tr] % 4);
	CString st;
	st.Format(L"MIDI %d clef: %s (click chip to cycle)", tr + 1, kClefName[idx]);
	m_status.SetWindowText(st);
	if (CSasamiLayoutPaletteDlg* pal = CSasamiLayoutPaletteDlg::Instance())
		pal->InvalidateBody();
}

void CSasamiMidiScoreDlg::SetPartDrum(int tr, int drum)
{
	if (tr < 0 || tr >= SC_MIDI_CH) return;
	drum = drum ? 1 : 0;
	HistPush();
	ScMidiAddDrum(&m_doc, 0, tr, drum);
	if (drum) {
		m_ui.clefAuto[tr] = 0;
		m_ui.clef[tr] = 3;
		ScMidiAddClef(&m_doc, 0, tr, 3);
	} else {
		m_ui.clefAuto[tr] = 1;
		ScStaffDropKindOnCh(m_doc.ev, &m_doc.evCount, SC_EV_CLEF, tr);
		m_ui.clef[tr] = 0;
	}
	m_ui.visible[tr] = 1;
	m_curCh = tr;
	RefreshChComboLabels();
	if (m_ch.GetSafeHwnd()) m_ch.SetCurSel(m_curCh);
	RefreshProgLabels();
	UpdateInfoBar();
	NotifyEdited();
	CString st;
	st.Format(drum
		? L"MIDI %d → drum / GS-XG rhythm (KAKU1)"
		: L"MIDI %d → melodic (rhythm off)", tr + 1);
	m_status.SetWindowText(st);
}

void CSasamiMidiScoreDlg::NotifyEdited()
{
	PushDocToText();
	RefreshBoundRoll();
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	ScStaffInvalidateBodyRect(this, m_bodyRc);
	if (m_rollRc.Width() > 0)
		InvalidateRect(m_rollRc, FALSE);
}

void CSasamiMidiScoreDlg::RefreshBoundRoll()
{
	if (CSasamiPianoRollDlg* r = CSasamiPianoRollDlg::InstanceMidi())
		r->Refresh();
	if (m_ui.showRollSplit)
		InvalidateRect(m_rollRc, FALSE);
}

void CSasamiMidiScoreDlg::SyncMidiInCombos()
{
	if (!m_midiInDev.GetSafeHwnd()) return;
	ScScoreMidiInFillDeviceCombo(m_midiInDev.GetSafeHwnd());
	m_midiInCh.ResetContent();
	m_midiInCh.AddString(LL14(L"全て", L"All", L"Tous", L"Tutti", L"Todos", L"전체", L"全部", L"الكل", L"Все", L"Alle", L"Todos", L"Alles", L"Wszystkie", L"Tümü"));
	for (int i = 1; i <= 16; i++) {
		wchar_t s[16]; _snwprintf_s(s, _TRUNCATE, L"%d", i);
		m_midiInCh.AddString(s);
	}
	m_midiInCh.SetCurSel(m_midiIn.chFilter);
	m_midiInMode.ResetContent();
	m_midiInMode.AddString(LL14(L"OFF", L"OFF", L"OFF", L"OFF", L"OFF", L"OFF", L"关", L"OFF", L"OFF", L"AUS", L"OFF", L"UIT", L"WYŁ", L"KAPALI"));
	m_midiInMode.AddString(LL14(L"Step", L"Step", L"Pas", L"Step", L"Paso", L"스텝", L"步进", L"خطوة", L"Шаг", L"Schritt", L"Passo", L"Stap", L"Krok", L"Adım"));
	m_midiInMode.AddString(LL14(L"Realtime", L"Realtime", L"Temps réel", L"Realtime", L"Tiempo real", L"실시간", L"实时", L"فوري", L"Реалтайм", L"Echtzeit", L"Tempo real", L"Realtime", L"Realtime", L"Gerçek zaman"));
	m_midiInMode.SetCurSel(m_midiIn.mode);
	m_follow.ResetContent();
	m_follow.AddString(LL14(L"追従OFF", L"Follow OFF", L"Suivi OFF", L"Segui OFF", L"Seguir OFF", L"추종OFF", L"跟随关", L"تتبع OFF", L"След OFF", L"Folge AUS", L"Seguir OFF", L"Volgen UIT", L"Śledź OFF", L"Takip KAPALI"));
	m_follow.AddString(LL14(L"中央", L"Center", L"Centre", L"Centro", L"Centro", L"중앙", L"居中", L"وسط", L"Центр", L"Mitte", L"Centro", L"Midden", L"Środek", L"Merkez"));
	m_follow.AddString(LL14(L"ページ", L"Page", L"Page", L"Pagina", L"Página", L"페이지", L"翻页", L"صفحة", L"Страница", L"Seite", L"Página", L"Pagina", L"Strona", L"Sayfa"));
	m_follow.SetCurSel(m_ui.followMode);
	auto flat = [](CCustomComboBox& c) { if (c.GetSafeHwnd()) c.SetAeroMode(FALSE); };
	flat(m_midiInDev); flat(m_midiInCh); flat(m_midiInMode); flat(m_follow);
	if (m_btnArr.GetSafeHwnd()) { m_btnArr.SetAeroMode(FALSE); m_btnArr.SetFlat(TRUE); }
	if (m_btnChord.GetSafeHwnd()) { m_btnChord.SetAeroMode(FALSE); m_btnChord.SetFlat(TRUE); }
	if (m_btnPatt.GetSafeHwnd()) { m_btnPatt.SetAeroMode(FALSE); m_btnPatt.SetFlat(TRUE); }
	if (m_btnRoll.GetSafeHwnd()) { m_btnRoll.SetAeroMode(FALSE); m_btnRoll.SetFlat(TRUE); }
}

void CSasamiMidiScoreDlg::OnCbnMidiIn()
{
	if (!m_midiInDev.GetSafeHwnd()) return;
	const int di = m_midiInDev.GetCurSel();
	const int dev = (di >= 0) ? (int)m_midiInDev.GetItemData(di) : -1;
	const int ch = m_midiInCh.GetCurSel();
	const int mode = m_midiInMode.GetCurSel();
	m_midiIn.chFilter = (ch > 0) ? ch : 0;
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
		m_ui.previewActive = 0;
		m_metroBeat = 0;
		const UINT ms = (UINT)max(50.0, 60000.0 / max(1.0, bpm));
		SetTimer(kScMetroTimer, ms, NULL);
		m_status.SetWindowText(LL14(
			L"Realtime録音中 — 鍵盤を弾く（停止はモードOFF）",
			L"Realtime record — play keyboard (set mode OFF to stop)",
			L"Enregistrement temps réel — joue (mode OFF pour arrêter)",
			L"Registrazione realtime — suona (mode OFF per fermare)",
			L"Grabación realtime — toca (modo OFF para parar)",
			L"실시간 녹음 — 건반 연주 (정지는 모드 OFF)",
			L"实时录音 — 弹键盘（设为OFF停止）",
			L"تسجيل فوري — اعزف (OFF للإيقاف)",
			L"Реалтайм запись — играйте (режим OFF для стопа)",
			L"Echtzeit-Aufnahme — spielen (Modus AUS zum Stoppen)",
			L"Gravação realtime — toque (modo OFF para parar)",
			L"Realtime-opname — speel (modus UIT om te stoppen)",
			L"Nagrywanie realtime — graj (tryb WYŁ aby zatrzymać)",
			L"Gerçek zaman kayıt — çalın (durdurmak için OFF)"));
	} else {
		KillTimer(kScMetroTimer);
		ScScoreMidiInStopRealtime(&m_midiIn);
		if (m_midiIn.mode == SC_MIDIIN_STEP)
			m_status.SetWindowText(LL14(L"Step入力 — NoteOnで赤バーに配置", L"Step entry — NoteOn places at red bar", L"Entrée pas — NoteOn au curseur", L"Step — NoteOn sul cursore", L"Paso — NoteOn en barra", L"스텝 입력 — NoteOn으로 배치", L"步进 — NoteOn在红条放置", L"خطوة — NoteOn عند الشريط", L"Шаг — NoteOn на красной черте", L"Schritt — NoteOn an Markierung", L"Passo — NoteOn na barra", L"Stap — NoteOn bij rode balk", L"Krok — NoteOn na czerwonym pasku", L"Adım — NoteOn kırmızı çubuğa"));
		else
			m_status.SetWindowText(LL14(L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In 关", L"MIDI In OFF", L"MIDI In OFF", L"MIDI In AUS", L"MIDI In OFF", L"MIDI In UIT", L"MIDI In WYŁ", L"MIDI In KAPALI"));
	}
}

void CSasamiMidiScoreDlg::OnCbnFollow()
{
	const int s = m_follow.GetCurSel();
	if (s >= 0) m_ui.followMode = s;
}

void CSasamiMidiScoreDlg::ApplyFollowScroll()
{
	ScStaffApplyFollowScrollSmooth(&m_ui, m_doc.ev, m_doc.evCount);
}

void CSasamiMidiScoreDlg::ApplyMuteSoloToLive()
{
	int anySolo = 0;
	for (int i = 0; i < m_ui.trackCount; i++)
		if (m_ui.solo[i]) { anySolo = 1; break; }
	int hear[32];
	memset(hear, 0, sizeof(hear));
	for (int i = 0; i < m_ui.trackCount && i < 32; i++) {
		int muted = m_ui.mute[i] ? 1 : 0;
		if (anySolo && !m_ui.solo[i]) muted = 1;
		hear[i] = muted ? 0 : 1;
	}
	/* 32ch は下位4bitが同じ。鳴っている側と同じチャンネルへ CC7=0 を送るとソロも無音になる。 */
	int heardNib[2][16];
	memset(heardNib, 0, sizeof(heardNib));
	for (int i = 0; i < 32; i++)
		if (hear[i]) heardNib[i / 16][i & 15] = 1;
	static uint32_t s_mutedBits = 0;
	uint32_t want = 0;
	for (int i = 0; i < m_ui.trackCount && i < 32; i++) {
		if (hear[i]) continue;
		const int nib = i & 15;
		const int port = i / 16;
		if (heardNib[port][nib] || heardNib[port ^ 1][nib]) continue;
		want |= (1u << i);
	}
	if (want == s_mutedBits) return;
	for (int i = 0; i < 32; i++) {
		const int nowM = (want & (1u << i)) ? 1 : 0;
		const int wasM = (s_mutedBits & (1u << i)) ? 1 : 0;
		if (nowM == wasM) continue;
		const int vol = nowM ? 0 : 100;
		VstLiveMidiToPart(i + 1, (DWORD)(0xB0 | (i & 0x0F)) | (7 << 8) | ((DWORD)vol << 16));
	}
	s_mutedBits = want;
}

void CSasamiMidiScoreDlg::NotifyMuteSolo()
{
	ApplyMuteSoloToLive();
}

void CSasamiMidiScoreDlg::SetStripCcAtTick(int kind, uint32_t tick, int value0to127)
{
	if (m_ui.stripCount <= 0) return;
	int v = value0to127;
	if (v < 0) v = 0;
	if (v > 127) v = 127;
	const int col = ScStaffStripTickToCol(&m_ui, tick);
	if (col < 0) return;
	for (int L = 0; L < m_ui.stripCount && L < SC_STRIP_LANES_MAX; L++) {
		if (m_ui.stripKind[L] != kind) continue;
		m_ui.strip[L][col] = (uint8_t)v;
	}
	ScStaffApplyStripToDocMidi(&m_doc, m_curCh, &m_ui);
}

LRESULT CSasamiMidiScoreDlg::OnScoreMidi(WPARAM w, LPARAM l)
{
	const DWORD msg = (DWORD)w;
	const int st = (int)(msg & 0xF0);
	const int data1 = (int)((msg >> 8) & 0xFF);
	const int data2 = (int)((msg >> 16) & 0xFF);
	const int part = m_curCh + 1;
	const int softStep = (int)l;
	if (softStep) {
		ScSoftKeySetPart(m_curCh);
		const int dur = m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN;
		if (softStep == SC_SOFTKEY_STEP_REST) {
			m_ui.markerTick += (uint32_t)dur;
		} else if (softStep == SC_SOFTKEY_STEP_BACK) {
			const uint32_t back = m_ui.markerTick >= (uint32_t)dur ? m_ui.markerTick - (uint32_t)dur : 0;
			HistPush();
			ScStaffSelClear(&m_ui);
			int n = 0;
			for (int i = 0; i < m_doc.evCount; i++) {
				const ScEvent& e = m_doc.ev[i];
				if (e.kind == SC_EV_NOTE && e.ch == (uint8_t)m_curCh && e.tick == back) continue;
				m_doc.ev[n++] = e;
			}
			m_doc.evCount = n;
			m_ui.markerTick = back;
			RefreshStrip();
			PushDocToText();
		} else if (softStep == SC_SOFTKEY_STEP_NOTE && st == 0x90 && data2 > 0) {
			HistPush();
			if (m_ui.chordMode && m_ui.chordVoices >= 2) {
				ScChordPlaceAt(m_doc.ev, &m_doc.evCount, SC_EV_MAX, m_curCh,
					m_ui.markerTick, data1, dur, data2, 100, m_ui.chordType, m_ui.chordVoices,
					SC_EV_NOTE, 0);
			} else {
				ScMidiAddNote(&m_doc, m_ui.markerTick, m_curCh, data1, dur, data2);
			}
			m_ui.markerTick += (uint32_t)dur;
			VstLiveAuditionNote(part, data1, data2, 200);
			RefreshStrip();
			PushDocToText();
		}
		{
			const int pxBeat = m_ui.pxBeat > 0 ? m_ui.pxBeat : SC_PX_BEAT_DEFAULT;
			const int margin = ScStaffClefMarginPx(&m_ui, m_doc.ev, m_doc.evCount);
			const int x = (int)((m_ui.markerTick * (uint32_t)pxBeat) / SC_PPQN) + margin;
			const int viewW = m_gridRc.Width();
			if (viewW > 80 && (x < m_ui.scrollX + margin || x > m_ui.scrollX + viewW - 40)) {
				m_ui.scrollX = max(0, x - viewW / 3);
				UpdateScrollBars();
			}
		}
		InvalidateRect(m_bodyRc, FALSE);
		if (m_rollRc.Width() > 0) InvalidateRect(m_rollRc, FALSE);
		return 0;
	}

	if (st == 0xB0) {
		const int sk = ScStaffStripKindFromCc(data1);
		if (sk >= 0) SetStripCcAtTick(sk, m_ui.markerTick, data2);
		else if (data1 == 64) {
			HistPush();
			if (data2 >= 64) ScMidiAddPedalOn(&m_doc, m_ui.markerTick, m_curCh, m_ui.markStack);
			else ScMidiAddPedalOff(&m_doc, m_ui.markerTick, m_curCh, m_ui.markStack);
			InvalidateRect(m_bodyRc, FALSE);
		}
		VstLiveMidiToPart(part, msg);
		return 0;
	}
	if (st == 0xE0) {
		const int bend14 = data1 | (data2 << 7);
		const int as7 = bend14 >> 7; /* 0..127 */
		SetStripCcAtTick(SC_STRIP_PITCH, m_ui.markerTick, as7);
		VstLiveMidiToPart(part, msg);
		return 0;
	}
	if (st == 0x90 && data2 > 0) {
		const int vel = ScScoreMidiInMapVelocity(&m_midiIn, data2);
		if (m_midiIn.mode == SC_MIDIIN_STEP) {
			HistPush();
			int dur = m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN;
			if (m_ui.chordMode && m_ui.chordVoices >= 2) {
				ScChordPlaceAt(m_doc.ev, &m_doc.evCount, SC_EV_MAX, m_curCh,
					m_ui.markerTick, data1, dur, vel, 100, m_ui.chordType, m_ui.chordVoices,
					SC_EV_NOTE, 0);
			} else {
				ScMidiAddNote(&m_doc, m_ui.markerTick, m_curCh, data1, dur, vel);
			}
			m_ui.markerTick += (uint32_t)dur;
			VstLiveAuditionNote(part, data1, vel, 200);
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		} else if (m_midiIn.mode == SC_MIDIIN_REALTIME && m_midiIn.recording) {
			uint32_t tick = ScScoreMidiInNowTick(&m_midiIn, SC_PPQN);
			tick = ScScoreMidiInQuantizeTick(&m_midiIn, tick, SC_PPQN, 1);
			m_midiIn.heldNote[data1 & 127] = vel > 0 ? vel : 1;
			m_midiIn.heldOnTick[data1 & 127] = tick;
			VstLiveMidiToPart(part, msg);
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
			const int vel = ScScoreMidiInMapVelocity(&m_midiIn, m_midiIn.heldNote[data1 & 127]);
			HistPush();
			ScMidiAddNote(&m_doc, t0, m_curCh, data1, dur, vel);
			m_midiIn.heldNote[data1 & 127] = 0;
			RefreshStrip();
			InvalidateRect(m_bodyRc, FALSE);
		}
		VstLiveMidiToPart(part, msg);
		return 0;
	}
	return 0;
}

LRESULT CSasamiMidiScoreDlg::OnPalQueryState(WPARAM, LPARAM lParam)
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

LRESULT CSasamiMidiScoreDlg::OnPalLayout(WPARAM w, LPARAM l)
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

void CSasamiMidiScoreDlg::ApplyLayoutPalCmd(int cmdId)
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
		ScMidiAddKey(&m_doc, barTick, ks);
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
			ScMidiAddKey(&m_doc, barTick, ks);
			m_ui.keySig = ks;
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_CLEF_AUTO) {
		HistPush();
		m_ui.clefAuto[m_curCh] = 1;
		ScStaffDropKindOnCh(m_doc.ev, &m_doc.evCount, SC_EV_CLEF, m_curCh);
		ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		PushDocToText();
		goto refresh_pal;
	}
	if (cmdId >= SASAMI_PAL_CMD_CLEF_G && cmdId <= SASAMI_PAL_CMD_CLEF_DR) {
		const int clef = cmdId - SASAMI_PAL_CMD_CLEF_G;
		HistPush();
		m_ui.clefAuto[m_curCh] = 0;
		ScMidiAddClef(&m_doc, barTick, m_curCh, clef);
		m_ui.clef[m_curCh] = clef;
		ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
		UpdateScrollBars();
		InvalidateRect(m_bodyRc, FALSE);
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_PLUS || cmdId == SASAMI_PAL_CMD_TR_MINUS) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_PLUS) ? 1 : -1;
		const int n = ScTransposeSelected(m_doc.ev, m_doc.evCount, &m_ui, semi);
		if (n > 0) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_SEL_P12 || cmdId == SASAMI_PAL_CMD_TR_SEL_M12) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_SEL_P12) ? 12 : -12;
		const int n = ScTransposeSelected(m_doc.ev, m_doc.evCount, &m_ui, semi);
		if (n > 0) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_PART_PLUS || cmdId == SASAMI_PAL_CMD_TR_PART_MINUS) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_PART_PLUS) ? 1 : -1;
		const int n = ScTransposeChannel(m_doc.ev, m_doc.evCount, m_curCh, semi);
		if (n > 0) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
	if (cmdId == SASAMI_PAL_CMD_TR_ALL_PLUS || cmdId == SASAMI_PAL_CMD_TR_ALL_MINUS) {
		HistPush();
		const int semi = (cmdId == SASAMI_PAL_CMD_TR_ALL_PLUS) ? 1 : -1;
		const int n = ScTransposeAll(m_doc.ev, m_doc.evCount, semi);
		if (n > 0) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
		}
		goto refresh_pal;
	}
refresh_pal:
	if (CSasamiLayoutPaletteDlg* pal = CSasamiLayoutPaletteDlg::Instance())
		pal->InvalidateBody();
}

void CSasamiMidiScoreDlg::ApplyMeterAtBar(uint32_t tick, int numer, int denom)
{
	HistPush();
	const int defN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	const int defD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	tick = ScStaffSnapToBarTick(m_doc.ev, m_doc.evCount, tick, defN, defD);
	if (ScMidiAddMeter(&m_doc, tick, numer, denom)) {
		SyncMeterFromDoc();
		PushDocToText();
		InvalidateRect(m_bodyRc, FALSE);
		CString st;
		st.Format(L"@METER %d/%d @ bar tick %u", numer, denom, (unsigned)tick);
		m_status.SetWindowText(st);
	}
}

UINT CSasamiMidiScoreDlg::RunLayoutMenu(uint32_t atTick, CPoint screenPt)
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
	meter->AddCommand(9511, LL14(L"拍子を指定…", L"Custom meter…", L"Mesure perso…", L"Misura personalizzata…", L"Compás personalizado…",
		L"박자 지정…", L"自定义拍号…", L"إيقاع مخصص…", L"Свой размер…", L"Taktart eingeben…", L"Compasso personalizado…", L"Maat invoeren…", L"Metrum…", L"Ölçü…"));
	meter->AddCommand(9513, LL14(L"拍子変更を削除", L"Remove meter change", L"Supprimer mesure", L"Rimuovi misura", L"Quitar compás",
		L"박자 삭제", L"删除拍号变更", L"حذف الإيقاع", L"Удалить размер", L"Taktart entfernen", L"Remover compasso", L"Maat verwijderen", L"Usuń metrum", L"Ölçüyü sil"));
	menu.AddCommand(9512, LL14(L"調号…", L"Key signature…", L"Armature…", L"Armatura…", L"Armadura…",
		L"조표…", L"调号…", L"دليل…", L"Тональность…", L"Vorzeichen…", L"Armadura…", L"Toonsoort…", L"Tonacja…", L"Armatür…"));
	menu.AddSeparator();
	CCustomPopupMenu* tr = menu.AddSubMenu(LL14(L"移調", L"Transpose", L"Transposer", L"Trasporre", L"Transponer",
		L"이조", L"移调", L"نقل", L"Транспонирование", L"Transponieren", L"Transpor", L"Transponeren", L"Transponuj", L"Transpoze"), L"");
	tr->AddCommand(9520, LL14(L"選択 +1半音", L"Selection +1 semitone", L"Sélection +1 demi-ton", L"Selezione +1 semitono", L"Selección +1 semitono",
		L"선택 +1", L"选区 +1半音", L"تحديد +1", L"Выделение +1", L"Auswahl +1 Halbton", L"Seleção +1", L"Selectie +1", L"Zaznaczenie +1", L"Seçim +1"));
	tr->AddCommand(9521, LL14(L"選択 -1半音", L"Selection -1 semitone", L"Sélection -1", L"Selezione -1", L"Selección -1",
		L"선택 -1", L"选区 -1半音", L"تحديد -1", L"Выделение -1", L"Auswahl -1", L"Seleção -1", L"Selectie -1", L"Zaznaczenie -1", L"Seçim -1"));
	tr->AddCommand(9522, LL14(L"選択 +1オクターブ", L"Selection +1 octave", L"Sélection +1 octave", L"Selezione +1 ottava", L"Selección +1 octava",
		L"선택 +12", L"选区 +1八度", L"تحديد +12", L"Выделение +12", L"Auswahl +1 Oktave", L"Seleção +12", L"Selectie +12", L"Zaznaczenie +12", L"Seçim +12"));
	tr->AddCommand(9523, LL14(L"選択 -1オクターブ", L"Selection -1 octave", L"Sélection -1 octave", L"Selezione -1 ottava", L"Selección -1 octava",
		L"선택 -12", L"选区 -1八度", L"تحديد -12", L"Выделение -12", L"Auswahl -1 Oktave", L"Seleção -12", L"Selectie -12", L"Zaznaczenie -12", L"Seçim -12"));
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
		if (CSasamiSimpleInputDlg::AskNumber(this, LL14(L"拍子", L"Time signature", L"Mesure", L"Misura", L"Compás",
			L"박자", L"拍号", L"إيقاع", L"Размер", L"Taktart", L"Compasso", L"Maat", L"Metrum", L"Ölçü"),
			LL14(L"分子 (1–32)", L"Numerator (1–32)", L"Numérateur", L"Numeratore", L"Numerador",
			L"분자", L"分子", L"البسط", L"Числитель", L"Zähler", L"Numerador", L"Teller", L"Licznik", L"Pay"),
			numer, 1, 32, &numer) == IDOK
			&& CSasamiSimpleInputDlg::AskNumber(this, LL14(L"拍子", L"Time signature", L"Mesure", L"Misura", L"Compás",
				L"박자", L"拍号", L"إيقاع", L"Размер", L"Taktart", L"Compasso", L"Maat", L"Metrum", L"Ölçü"),
				LL14(L"分母 (1–32)", L"Denominator (1–32)", L"Dénominateur", L"Denominatore", L"Denominador",
				L"분모", L"分母", L"المقام", L"Знаменатель", L"Nenner", L"Denominador", L"Noemer", L"Mianownik", L"Payda"),
				denom, 1, 32, &denom) == IDOK)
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
		PushDocToText();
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
			n = ScTransposeSelected(m_doc.ev, m_doc.evCount, &m_ui, semi);
		else if (cmd == 9524 || cmd == 9525)
			n = ScTransposeChannel(m_doc.ev, m_doc.evCount, m_curCh, semi);
		else
			n = ScTransposeAll(m_doc.ev, m_doc.evCount, semi);
		if (n > 0) {
			PushDocToText();
			InvalidateRect(m_bodyRc, FALSE);
			CString st;
			st.Format(LL14(L"移調 %d 音", L"Transposed %d notes", L"%d notes transposées", L"%d note trasposte", L"%d notas transpueltas",
				L"%d음 이조", L"移调 %d 个音", L"%d نغمة", L"Транспонировано %d", L"%d Noten transponiert", L"%d notas", L"%d noten", L"%d nut", L"%d nota"), n);
			m_status.SetWindowText(st);
		}
	}
	return cmd;
}

void CSasamiMidiScoreDlg::OnBnClickedLayout()
{
	CRect rc;
	if (m_btnLayout.GetSafeHwnd())
		m_btnLayout.GetWindowRect(&rc);
	else
		GetWindowRect(&rc);
	CPoint pt(rc.left, rc.bottom);
	CSasamiLayoutPaletteDlg::OpenNear(this, pt);
}

void CSasamiMidiScoreDlg::SetPreviewBtn(int playing)
{
	if (!m_btnPlay.GetSafeHwnd()) return;
	if (playing)
		m_btnPlay.SetWindowText(LL14(L"停止", L"Stop", L"Stop", L"Stop", L"Detener",
			L"정지", L"停止", L"إيقاف", L"Стоп", L"Stopp", L"Parar", L"Stop", L"Stop", L"Durdur"));
	else
		m_btnPlay.SetWindowText(LL14(L"再生確認", L"Preview", L"Aperçu", L"Anteprima", L"Vista previa",
			L"미리듣기", L"试听", L"معاينة", L"Просмотр", L"Vorschau", L"Prévia", L"Voorbeeld", L"Podgląd", L"Önizle"));
}

static void MidiPreviewStopThunk(void* ctx)
{
	((CSasamiMidiScoreDlg*)ctx)->AutoArrangeStop();
}

void CSasamiMidiScoreDlg::AutoArrangeStop()
{
	ScStaffStopHostPreview(&m_ui);
	KillTimer(kScPreviewTimer);
	SetPreviewBtn(0);
	InvalidateRect(m_bodyRc, FALSE);
}

void CSasamiMidiScoreDlg::AutoArrangeRefresh()
{
	RefreshProgLabels();
	ScStaffEnsureGlobalTempoFromDoc(&m_ui, m_doc.ev, m_doc.evCount, 120);
	ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
	UpdateScrollBars();
	NotifyEdited();
}

int CSasamiMidiScoreDlg::AutoArrangePreview()
{
	const uint32_t saved = m_ui.markerTick;
	m_ui.markerTick = 0;
	OnBnClickedPlay();
	m_ui.markerTick = saved;
	return m_ui.previewActive ? 1 : 0;
}

static void MidiAaRefresh(void* ctx) { ((CSasamiMidiScoreDlg*)ctx)->AutoArrangeRefresh(); }
static void MidiAaStop(void* ctx) { ((CSasamiMidiScoreDlg*)ctx)->AutoArrangeStop(); }
static int MidiAaPreview(void* ctx) { return ((CSasamiMidiScoreDlg*)ctx)->AutoArrangePreview(); }

void CSasamiMidiScoreDlg::OpenAutoArrange()
{
	ScAutoArrangeHost host;
	memset(&host, 0, sizeof(host));
	host.ev = m_doc.ev;
	host.evCount = &m_doc.evCount;
	host.evMax = SC_EV_MAX;
	host.ui = &m_ui;
	host.hist = &m_hist;
	host.isFm = 0;
	host.curPart = m_curCh;
	host.defMeterN = m_ui.meterNumer > 0 ? m_ui.meterNumer : 4;
	host.defMeterD = m_ui.meterDenom > 0 ? m_ui.meterDenom : 4;
	host.defKey = m_ui.keySig;
	host.tempoT = &m_doc.tempoT;
	host.gsMap = m_doc.gsMap;
	host.ctx = this;
	host.refresh = MidiAaRefresh;
	host.preview = MidiAaPreview;
	host.stop = MidiAaStop;
	const int aaOk = (ScAutoArrangeDlgRun(&host) == IDOK) ? 1 : 0;
	ScStaffRepaintChrome(this, m_bodyRc.top);
	if (aaOk) {
		/* 足りないパートの先頭だけ音色を足す。試し再生はここでは始めない。 */
		StampMapTones(ScStaffScorePreviewOut() == SC_OUT_XG ? 1 : 0, 0);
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

static const wchar_t* ScArrangePresetTip(int preset)
{
	switch (preset) {
	case SC_ARR_HUMANIZE: return LL14(
		L"音の強さ（ベロシティ）と長さに自然な揺らぎを付けます（未選択なら現在パートに適用）",
		L"Add natural variation to velocity and gate length (applies to current part if nothing selected)",
		L"Ajouter des nuances naturelles de vélocité et durée", L"Aggiungi variazioni naturali a dinamica e durata", L"Añadir variación natural de velocidad y duración",
		L"벨로시티와 길이에 자연스러운 흔들림 추가", L"为力度和时值添加自然起伏", L"إضافة تنوع طبيعي للسرعة والمدة",
		L"Добавить естественные нюансы громкости и длительности", L"Natürliche Schwankungen für Dynamik und Länge",
		L"Adicionar variação natural de velocidade e duração", L"Natuurlijke variatie in aanslag en lengte",
		L"Dodaj naturalne wahania dynamiki i długości", L"Hız ve uzunluğa doğal çeşitlilik ekle");
	case SC_ARR_PUSH_PULL: return LL14(
		L"発音タイミングを拍に合わせてわずかに前後させ、ノリ（グルーヴ）を出します",
		L"Subtly nudge note timing ahead/behind the beat for natural groove",
		L"Décaler subtilement le timing pour un groove naturel", L"Sposta leggermente il timing per groove naturale", L"Desplazar levemente el tiempo para groove natural",
		L"박자에 맞춰 타이밍을 미세하게 앞뒤로 밀어 그루브 생성", L"按拍位微调发声时机营造律动", L"إزاحة التوقيت قليلاً لإضافة إيقاع حي",
		L"Слегка сдвигать тайминг для живого грува", L"Timing dezent vor/hinter den Schlag schieben",
		L"Deslocar sutilmente o tempo para groove natural", L"Timing subtiel verschuiven voor groove",
		L"Subtelnie przesuń czas dla naturalnego groove'u", L"Doğal groove için zamanlamayı hafifçe kaydır");
	case SC_ARR_EXP_WAVE: return LL14(
		L"4小節周期で強弱のうねり（クレッシェンド／デクレッシェンド）を付けます",
		L"Shape velocity with a smooth 4-bar crescendo/decrescendo swell",
		L"Créer une vague de dynamique sur 4 mesures", L"Crea un'onda dinamica su 4 battute", L"Crear onda dinámica suave cada 4 compases",
		L"4마디 주기로 강약의 물결을 만듭니다", L"按4小节周期塑造强弱起伏", L"تشكيل تموج ديناميكي كل 4 موازير",
		L"Плавная волна динамики на 4 такта", L"Weiche 4-Takt-Dynamikwelle erzeugen",
		L"Criar onda suave de dinâmica a cada 4 compassos", L"Vloeiende dynamiekgolf over 4 maten",
		L"Płynna fala dynamiki co 4 takty", L"4 ölçülük yumuşak dinamik dalga oluştur");
	case SC_ARR_DRUM_HUMAN: return LL14(
		L"ドラムのキック・スネア・ハイハットに強弱アクセントと実演の揺らぎを付けます",
		L"Humanize drum kit velocities (kick, snare, hi-hat accents and feel)",
		L"Humaniser la batterie (grosse caisse, caisse claire, charleston)", L"Umanizza batteria (cassa, rullante, charleston)", L"Humanizar batería (bombo, caja, charles)",
		L"드럼 킥·스네어·하이햇에 실연 강약과 느낌을 부여", L"为底鼓/军鼓/踩镲赋予真人强弱感", L"إضفاء طابع حي على الطبول",
		L"Оживить барабаны (бочка, малый, хай-хэт)", L"Schlagzeug-Dynamik (Kick, Snare, Hi-Hat) beleben",
		L"Humanizar bateria (bumbo, caixa, chimbal)", L"Drums realistischer maken (kick, snare, hi-hat)",
		L"Ożyw dynamikę perkusji (stopa, werbel, hi-hat)", L"Davula canlı dinamik hissi ver");
	default: return L"";
	}
}

void CSasamiMidiScoreDlg::OnBnClickedArr()
{
	static int s_lastPreset = SC_ARR_HUMANIZE;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCommand(9550, LL14(L"自動伴奏…", L"Auto accompaniment…", L"Accompagnement auto…", L"Accompagnamento auto…", L"Acompañamiento auto…",
		L"자동 반주…", L"自动伴奏…", L"مرافقة تلقائية…", L"Автоаккомпанемент…", L"Auto-Begleitung…", L"Acompanhamento auto…", L"Auto-begeleiding…", L"Automatyczny akompaniament…", L"Otomatik eşlik…"),
		LL14(L"ジャンル・構成を選んでイントロ〜エンディングまでの自動伴奏を生成します", L"Generate full intro-to-ending accompaniment by genre and style",
			L"Générer un accompagnement complet selon le genre", L"Genera accompagnamento completo per genere", L"Generar acompañamiento completo por género",
			L"장르와 구성을 선택해 자동 반주를 생성합니다", L"选择曲风和结构自动生成完整伴奏", L"توليد مرافقة موسيقية كاملة",
			L"Создать автоаккомпанемент по стилю", L"Vollständige Begleitung nach Stil erzeugen", L"Gerar acompanhamento completo por estilo", L"Volledige begeleiding op stijl genereren", L"Wygeneruj pełny akompaniament", L"Tarza göre otomatik eşlik üret"));
	menu.AddSeparator();
	for (int i = 0; i < SC_ARR_COUNT; i++)
		menu.AddCheck(9200 + i, ScArrangePresetName(i), s_lastPreset == i, ScArrangePresetTip(i));
	menu.AddSeparator();
	menu.AddCommand(9210, LL14(L"選択に適用", L"Apply to selection", L"Sélection", L"Selezione", L"Selección", L"선택", L"选区", L"تحديد", L"Выделение", L"Auswahl", L"Seleção", L"Selectie", L"Zaznaczenie", L"Seçim"),
		LL14(L"現在チェック中の表情付けを選択音符に適用します（未選択なら現在パート）", L"Apply checked preset to selected notes (or current part if none selected)",
			L"Appliquer à la sélection", L"Applica alla selezione", L"Aplicar a la selección", L"선택 음표에 적용", L"应用到选区", L"تطبيق على التحديد", L"Применить к выделению", L"Auf Auswahl anwenden", L"Aplicar à seleção", L"Op selectie toepassen", L"Zastosuj do zaznaczenia", L"Seçime uygula"));
	menu.AddCommand(9211, LL14(L"パートに適用", L"Apply to part", L"Partie", L"Parte", L"Parte", L"파트", L"声部", L"جزء", L"Партия", L"Part", L"Parte", L"Partij", L"Partia", L"Parti"),
		LL14(L"現在チェック中の表情付けを今のパート全体に適用します", L"Apply checked preset to all notes in the current part",
			L"Appliquer à la partie", L"Applica alla parte", L"Aplicar a la parte", L"현재 파트 전체에 적용", L"应用到当前声部", L"تطبيق على الجزء", L"Применить к партии", L"Auf aktuellen Part anwenden", L"Aplicar à parte", L"Op huidige partij toepassen", L"Zastosuj do partii", L"Geçerli partiye uygula"));
	menu.AddCommand(9212, LL14(L"全体に適用", L"Apply to all", L"Tout", L"Tutto", L"Todo", L"전체", L"全部", L"الكل", L"Всё", L"Alles", L"Tudo", L"Alles", L"Wszystko", L"Tümü"),
		LL14(L"現在チェック中の表情付けを全パートのすべての音符に適用します", L"Apply checked preset to every note across all parts",
			L"Appliquer à tout", L"Applica a tutto", L"Aplicar a todo", L"모든 파트 전체에 적용", L"应用到全部声部", L"تطبيق على الكل", L"Применить ко всем партиям", L"Auf alle Parts anwenden", L"Aplicar a tudo", L"Op alles toepassen", L"Zastosuj do całości", L"Tümüne uygula"));
	CPoint pt; GetCursorPos(&pt);
	const UINT cmd = menu.Track(pt, this);
	if (cmd == 9550) {
		OpenAutoArrange();
		return;
	}
	int runScope = -1;
	int runStrength = 60;
	if (cmd >= 9200 && cmd < 9200 + (UINT)SC_ARR_COUNT) {
		s_lastPreset = (int)(cmd - 9200);
		runScope = SC_ARR_SEL; /* 未選択時は ScArrangeApply 内で現在パートへ自動フォールバック */
		runStrength = 60;
	} else if (cmd >= 9210 && cmd <= 9212) {
		runScope = (int)(cmd - 9210);
		runStrength = 60;
	}
	if (runScope >= 0) {
		HistPush();
		const int n = ScArrangeApply(m_doc.ev, &m_doc.evCount, &m_ui, m_curCh, runScope, s_lastPreset, runStrength);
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
			st.Format(LL14(L"%s: 対象の音符がありません（先に音符を入力してください）", L"%s: no notes in scope",
				L"%s : aucune note ciblée", L"%s: nessuna nota trovata", L"%s: sin notas en el ámbito",
				L"%s: 대상 음표가 없습니다", L"%s：没有目标音符", L"%s: لا توجد نغمات",
				L"%s: нет нот в области", L"%s: keine Noten im Bereich", L"%s: sem notas no alvo",
				L"%s: geen noten gevonden", L"%s: brak nut w zakresie", L"%s: hedef nota yok"),
				ScArrangePresetName(s_lastPreset));
		m_status.SetWindowText(st);
	}
}

void CSasamiMidiScoreDlg::OnBnClickedChord()
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	for (int i = 0; i < SC_CHORD_TYPE_COUNT; i++)
		menu.AddCheck(9300 + i, ScChordTypeName(i), m_ui.chordMode && m_ui.chordType == i,
			LL14(L"選ぶとチェックが付き、譜面をクリックした音の高さからこの和音を1クリック配置します（再選択でOFF）",
				L"Check to stamp this chord type on every staff click (click again to turn OFF)",
				L"Cocher pour poser cet accord en un clic", L"Spunta per inserire questo accordo con un clic", L"Marcar para colocar este acorde al hacer clic",
				L"선택하면 클릭할 때마다 이 화음을 배치합니다", L"勾选后每次点击谱面都会放置此和弦", L"انقر لوضع هذا الوتر", L"Ставить этот аккорд одним кликом", L"Bei jedem Klick diesen Akkord setzen", L"Marque para colocar este acorde ao clicar", L"Vink aan om dit akkoord met één klik te plaatsen", L"Zaznacz aby wstawiać ten akord kliknięciem", L"Her tıklamada bu akoru yerleştirmek için seç"));
	menu.AddSeparator();
	menu.AddCommand(9320, LL14(L"選択を和音化", L"Expand selection", L"Étendre sélection", L"Espandi selezione", L"Expandir selección", L"선택 화음화", L"选区成和弦", L"توسيع", L"Расширить", L"Auswahl erweitern", L"Expandir", L"Uitbreiden", L"Rozszerz", L"Seçimi genişlet"),
		LL14(L"選択中の単音に構成音を足して和音にします（未選択なら現在パート全体）", L"Add chord tones above selected notes (or whole current part)",
			L"Transformer les notes sélectionnées en accords", L"Espandi le note selezionate in accordi", L"Convertir notas seleccionadas en acordes", L"선택한 단음에 화음 구성음을 추가합니다", L"将选中单音扩展为和弦", L"توسيع النغمات المحددة لأوتار", L"Превратить выбранные ноты в аккорды", L"Markierte Noten zu Akkorden erweitern", L"Transformar notas em acordes", L"Geselecteerde noten uitbreiden tot akkoorden", L"Rozwiń zaznaczone nuty w akordy", L"Seçili notaları akora dönüştür"));
	menu.AddCommand(9321, LL14(L"コード記号…", L"From symbol…", L"Symbole…", L"Simbolo…", L"Símbolo…", L"코드 기호…", L"和弦记号…", L"رمز…", L"Символ…", L"Symbol…", L"Símbolo…", L"Symbool…", L"Symbol…", L"Sembol…"),
		LL14(L"「C」「Am7」「G7」などのコード名を入力して赤いマーカー位置に和音を配置します", L"Type a chord symbol like C, Am7, G7 and place it at the red marker",
			L"Saisir un symbole d'accord (C, Am7, G7…)", L"Inserisci un simbolo di accordo (C, Am7, G7…)", L"Escribir un símbolo de acorde (C, Am7, G7…)", L"C, Am7, G7 같은 코드 이름을 입력해 배치", L"输入 C/Am7/G7 等和弦名在红标记处生成", L"إدخال رمز وتر مثل C أو Am7", L"Ввести символ аккорда (C, Am7, G7…)", L"Akkordsymbol (C, Am7, G7…) eingeben", L"Digitar símbolo de acorde (C, Am7, G7…)", L"Akkoordsymbool invoeren (C, Am7, G7…)", L"Wpisz symbol akordu (C, Am7, G7…)", L"Akor sembolü gir (C, Am7, G7…)"));
	CPoint pt; GetCursorPos(&pt);
	const UINT cmd = menu.Track(pt, this);
	if (cmd >= 9300 && cmd < 9300 + (UINT)SC_CHORD_TYPE_COUNT) {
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
			ScChordFromSymbol(m_doc.ev, &m_doc.evCount, SC_EV_MAX, m_curCh,
				m_ui.markerTick, m_ui.placeDur > 0 ? m_ui.placeDur : SC_PPQN, 100, symBuf, 4);
			ScStaffUpdateContentExtent(&m_ui, m_doc.ev, m_doc.evCount);
			PushDocToText();
			RefreshBoundRoll();
			InvalidateRect(m_bodyRc, FALSE);
		}
	}
}

void CSasamiMidiScoreDlg::OnBnClickedPatt()
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	for (int i = 0; i < SC_PAT_COUNT; i++)
		menu.AddCheck(9400 + i, ScPatternName(i), m_ui.patternMode && m_ui.patternId == i,
			LL14(L"選ぶとチェックが付き、譜面をクリックした位置にこのリズムパターンを配置します（再選択でOFF）",
				L"Check to stamp this rhythm pattern on every staff click (click again to turn OFF)",
				L"Cocher pour poser ce motif en un clic", L"Spunta per inserire questo pattern con un clic", L"Marcar para colocar este patrón al hacer clic",
				L"선택하면 클릭할 때마다 이 리듬 패턴을 배치합니다", L"勾选后每次点击谱面都会放置此节奏型", L"انقر لوضع هذا النمط", L"Ставить этот ритм-паттерн одним кликом", L"Bei jedem Klick dieses Muster setzen", L"Marque para colocar este padrão ao clicar", L"Vink aan om dit patroon met één klik te plaatsen", L"Zaznacz aby wstawiać ten wzorzec kliknięciem", L"Her tıklamada bu deseni yerleştirmek için seç"));
	CPoint pt; GetCursorPos(&pt);
	const UINT cmd = menu.Track(pt, this);
	if (cmd >= 9400 && cmd < 9400 + (UINT)SC_PAT_COUNT) {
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

void CSasamiMidiScoreDlg::OnBnClickedKey()
{
	ScSoftKeyOpen(this, this, m_curCh);
}

void CSasamiMidiScoreDlg::OnBnClickedRoll()
{
	m_ui.showRollSplit ^= 1;
	LayoutChrome();
	CSasamiPianoRollDlg::OpenForMidi(this);
	ScStaffInvalidateBelowCaption(this);
}

