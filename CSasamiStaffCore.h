#pragma once
/* Shared staff-score geometry / paint / hit-test for SASAMI MIDI & FM score dialogs. */
#include "SasamiComposerDoc.h"
class CWnd;

enum {
	SC_STAFF_LINE_GAP0 = 6,
	SC_STAFF_PAD0 = 16,       /* inner staff block below bottom line (ledger uses ScStaffLedgerPad*) */
	SC_STAFF_LEDGER_PAD = 8,  /* minimum margin beyond extreme note head */
	SC_RHYTHM_PAD_LANE = 16,  /* OPNA RHY: px per BD..RIM lane (dedicated tall staff) */
	SC_RHYTHM_STAFF_PAD = 12, /* top/bottom pad around rhythm lanes */
	SC_NOTE_MIDI_MIN = 12,    /* O0C */
	SC_NOTE_MIDI_MAX = 120,   /* O9C */
	SC_PART_GAP = 12,         /* space between parts */
	SC_GRAND_STAFF_GAP = 20,  /* treble ↔ bass on grand staff */
	SC_TRACK_COL_W = 220,
	SC_NAME_BAND_H = 20, /* track title band — Meiryo headings were clipped at 16 */
	SC_CTRL_LANE_H = 22, /* one Tone or Exc/RPN lane */
	SC_PART_GAUGE_H = 64, /* name + Tone + Exc/RPN */
	SC_PART_DISABLED_H = 24, /* compact track-row when part disabled on score */
	SC_PART_FOLDED_H = 22,  /* name line only — staff and tone lanes hidden */
	SC_SUB_FOLD_H = 16,     /* one collapsed lane (Tone / Exc / a CC band) */
	SC_PART_ENABLE_W = 18,  /* left ● enable hit zone in track column */
	SC_PART_FOLD_W = 16,    /* ▶ / ▼ next to the enable mark */
	SC_CLEF_MARGIN = 58, /* space for clef before measure 1 */
	SC_LAYOUT_ZONE_W = 48, /* mid-score meter/clef/key strip */
	SC_SB_ZOOM_BTN = 22,    /* +/- zoom buttons beside scroll tracks */
	SC_STRIP_LANE_H = 72, /* default / 基本 */
	SC_STRIP_H_WIDE = 120,
	SC_STRIP_H_NARROW = 48,
	SC_GLOBAL_TEMPO_H = 36, /* compact global tempo band */
	SC_BAND_LABEL_W = 52,   /* left scale column — avoids title overlap */
	SC_PROP_H = 32,
	SC_TOOL_H = 28,
	SC_RULER_H = 24,
	SC_PX_BEAT_DEFAULT = 28,
	SC_PX_BEAT_MIN = 8,
	SC_PX_BEAT_MAX = 120,
	SC_STAFF_SCALE_MIN = 70,
	SC_STAFF_SCALE_MAX = 220,
	SC_MEASURE_BEATS = 4,
	SC_STRIP_LANES_MAX = 3,
	SC_STRIP_COLS_MAX = 4096, /* 1/64 × ~64 bars of 4/4 @ PPQN=48 */
	SC_MEASURES_DEFAULT = 64,
	SC_MEASURES_MAX = 2048,
	SC_SEL_MAX = 512,
	SC_CLIP_MAX = 4096
};

/* Left-gauge hit zones (ScStaffHitGauge). */
enum ScGaugeZone : int {
	SC_GAUGE_NONE = 0,
	SC_GAUGE_TONE = 1, /* VST / FM voice name */
	SC_GAUGE_PROG = 2, /* Prog / Exc row */
	SC_GAUGE_CLEF = 3  /* click [G]/[F]/[G+F] to cycle clef */
};

enum ScScoreTool : int {
	SC_TOOL_PENCIL = 0,
	SC_TOOL_ERASER = 1,
	SC_TOOL_SELECT = 2,
	SC_TOOL_TEMPO = 3,
	SC_TOOL_TIE = 4,
	SC_TOOL_METER = 5
};

enum ScStripKind : int {
	SC_STRIP_EXPR = 0, /* Expression CC11 */
	SC_STRIP_VOL = 1,  /* Volume CC7 / FM TL */
	SC_STRIP_PITCH = 2, /* pitch bend / detune, center=64 */
	SC_STRIP_GATE = 3,
	SC_STRIP_PAN = 4,  /* Pan CC10 */
	SC_STRIP_MOD = 5,  /* Modulation CC1 */
	SC_STRIP_PORTA_T = 6, /* Portamento time CC5 */
	SC_STRIP_HOLD = 7, /* Hold pedal CC64 */
	SC_STRIP_PORTA = 8, /* Portamento CC65 */
	SC_STRIP_SOST = 9, /* Sostenuto CC66 */
	SC_STRIP_SOFT = 10, /* Soft pedal CC67 */
	SC_STRIP_REVERB = 11, /* Reverb CC91 */
	SC_STRIP_CHORUS = 12, /* Chorus CC93 */
	SC_STRIP_DELAY = 13, /* Delay CC94 */
	SC_STRIP_VEL = 14, /* Note velocity */
	SC_STRIP_DATA = 15, /* Data entry CC6 */
	SC_STRIP_PORTA_CTL = 16, /* Portamento control CC84 */
	SC_STRIP_CHAT = 17, /* Channel aftertouch */
	SC_STRIP_POLYAT = 18, /* Polyphonic aftertouch */
	SC_STRIP_KIND_COUNT = 19,
	/* Insert FX params are not in KIND_COUNT. Slot0 params 0..31 = 64..95,
	   slot1 = 96..127. Fits the unsigned-char strip-kind pref. */
	SC_STRIP_FX_BASE = 64,
	SC_STRIP_FX_PARAMS = 32
};

/* Fixed per-part CC bands (inline above staff, SSW-style). */
enum ScPartBandKind : int {
	SC_PBAND_EXPR = 0,
	SC_PBAND_VOL = 1,
	SC_PBAND_PAN = 2,
	SC_PBAND_REVERB = 3,
	SC_PBAND_CHORUS = 4,
	SC_PBAND_DELAY = 5,
	SC_PBAND_MOD = 6,
	SC_PBAND_VEL = 7,
	SC_PBAND_KIND_COUNT = 8
};
#define SC_PBAND_DEFAULT_MASK ((1 << SC_PBAND_EXPR) | (1 << SC_PBAND_VOL) | (1 << SC_PBAND_REVERB) | (1 << SC_PBAND_CHORUS))

enum ScStripHeight : int {
	SC_STRIP_HGT_WIDE = 0,
	SC_STRIP_HGT_NORMAL = 1,
	SC_STRIP_HGT_NARROW = 2,
	SC_STRIP_HGT_COUNT = 3
};

/* Contextual help-bar topics (palette / tool / hover). */
enum ScHelpTopic : int {
	SC_HELP_DEFAULT = 0,
	SC_HELP_PENCIL,
	SC_HELP_ERASER,
	SC_HELP_SELECT,
	SC_HELP_TEMPO,
	SC_HELP_MARK,
	SC_HELP_LOOP_START,
	SC_HELP_LOOP_END,
	SC_HELP_PED_ON,
	SC_HELP_PED_OFF,
	SC_HELP_SVIB,
	SC_HELP_STREM,
	SC_HELP_SPAN,
	SC_HELP_SPORTA,
	SC_HELP_OTTAVA,
	SC_HELP_LOCO,
	SC_HELP_TIE,
	SC_HELP_FIT,
	SC_HELP_STRIP,
	SC_HELP_PLAY,
	SC_HELP_SPACE,
	SC_HELP_CH_PART,
	SC_HELP_REST,
	SC_HELP_TUPLET,
	SC_HELP_ACCIDENTAL,
	SC_HELP_NEST,
	SC_HELP_REPLACE,
	SC_HELP_PAL_NOTE,
	SC_HELP_METER,
	SC_HELP_COUNT
};

enum ScStripDraw : int {
	SC_STRIP_DRAW_PENCIL = 0, /* free hand */
	SC_STRIP_DRAW_LINE = 1,   /* straight */
	SC_STRIP_DRAW_CURVE = 2,  /* curved line */
	SC_STRIP_DRAW_SINE = 3,
	SC_STRIP_DRAW_FLAT = 4,
	SC_STRIP_DRAW_RANDOM = 5,
	SC_STRIP_DRAW_STEP = 6,
	SC_STRIP_DRAW_SAW = 7,
	SC_STRIP_DRAW_COUNT = 8
};

struct ScStaffUi {
	int scrollX;
	int scrollY;
	int pxBeat;
	int staffScale; /* 100 = default; scales line gap / staff height */
	int tool;
	int placeDur;
	int baseDur;
	int tuplet; /* 0=none, 3/5/6/8 */
	int triplet; /* legacy alias: non-zero when tuplet==3 */
	int dotted;
	int placeRest; /* 1 = placing rest of placeDur */
	int placeAccidental; /* -1 flat, 0 natural, +1 sharp — ghost/place UI */
	int selEv; /* primary selection; also first of selList when nSel>0 */
	int nSel;
	int selList[SC_SEL_MAX];
	int trackCount;
	int showCh32; /* 0 = channels 1–16 only. 1 = the rest of the list too. */
	int visible[32];
	int folded[32]; /* 1 = name line only. Staff, tone and control lanes stay hidden. */
	int laneFold[32]; /* bit0 = Tone collapsed, bit1 = Exc/RPN collapsed */
	int bandFold[32]; /* bit per ScPartBandKind — that strip collapses to a label */
	int mute[32];
	int solo[32];
	wchar_t names[32][32];
	int stripCount; /* 0..SC_STRIP_LANES_MAX (0 = no strip) */
	int stripKind[SC_STRIP_LANES_MAX];
	int stripLaneHgt[SC_STRIP_LANES_MAX]; /* ScStripHeight */
	int stripDraw; /* ScStripDraw: free / straight / curve / sine / flat / random / step / saw */
	int stripStepTicks; /* column = 1 beat fraction: PPQN..PPQN/16 (1/4..1/64) */
	uint8_t strip[SC_STRIP_LANES_MAX][SC_STRIP_COLS_MAX];
	int stripLineAnchorCol;
	int stripLineAnchorVal;
	int stripLineLane;
	/* Per-part remembered strip layout (loaded when channel changes). */
	int partStripCount[32];
	int partStripKind[32][SC_STRIP_LANES_MAX];
	int partStripLaneHgt[32][SC_STRIP_LANES_MAX];
	/* Global tempo band (top of score grid) + per-part CC bands. */
	int globalTempoBandOn;
	int globalTempoBandHgt; /* ScStripHeight */
	uint8_t globalTempoStrip[SC_STRIP_COLS_MAX]; /* BPM 20..255 per column */
	int partBandMask[32]; /* bitmask ScPartBandKind */
	int partBandHgt[32][SC_PBAND_KIND_COUNT];
	int bandEditTrack; /* -2=global tempo, -1=none */
	int bandEditKind; /* ScPartBandKind */
	int bandEditCol;
	uint8_t bandEditBuf[SC_STRIP_COLS_MAX];
	int helpTopic; /* ScHelpTopic */
	int dragEv;
	int dragOriginX;
	int marqueeOn;
	int marqueeX0, marqueeY0, marqueeX1, marqueeY1;
	int eraseDrag;
	int hoverValid;
	int hoverX, hoverY;
	int hoverTrack;
	int hoverNote;
	uint32_t hoverTick;
	int snapFit;
	int markStack; /* 0=replace same tick+kind (1-deep UX), 1=nest/stack */
	int contentTicks; /* for hscroll range */
	int contentTracks; /* for vscroll */
	/* transport / preview (SSW/Cubase-like) */
	uint32_t markerTick;   /* play-from position */
	int loopATick;         /* -1 = unset */
	int loopBTick;         /* -1 = unset */
	uint32_t playheadTick; /* live playhead while previewing */
	double playheadPos;    /* fractional ticks; the bar draws this */
	double playheadFrom;   /* glide start */
	double playheadAnchor; /* last engine tick */
	double playheadSpan;   /* seconds to cover the last engine step */
	LONGLONG playheadQpc;
	int previewActive;
	int paintOmitPlayhead; /* 1 = 譜面キャッシュ用。再生線と発音色は後から足す */
	int previewEngineSeen; /* 0 idle, 1 Plays() entered, 2 heard running */
	int transportMode;     /* 0=none 1=set marker 2=set A 3=set B */
	int markerSeekArmed;   /* seek to marker once after preview starts */
	uint32_t previewOriginTick; /* wav-from-marker: playhead = origin + heard */
	int previewWavMode;        /* 1 = score preview via wavout (ignore MIDI seek) */
	int followViewW;       /* score grid width for playhead auto-scroll (0=off) */
	int clef[32];          /* 0=treble 1=bass 2=grand (G+F) 3=drum/kit — display */
	int clefAuto[32];      /* 1=auto G/F/grand from note range; 0=user lock */
	wchar_t vstLabel[32][40]; /* Tone row: VST basename / FM voice name */
	int vstIsVst3[32];     /* 1=dedicated VST3 (GM drum map unknown → oval heads) */
	wchar_t progLabel[32][40]; /* Prog row under Tone: "Prog 68" / "ALG3 FB5" */
	int dragMode;          /* 0=none 1=resize-dur 2=move-pitch/tick */
	int meterNumer;        /* time signature numerator (default 4) */
	int meterDenom;        /* time signature denominator (default 4) */
	int isFmScore;         /* 1 = FM/OPNA score dialog */
	/* Per-track written note range for ledger pad (updated in ScStaffUpdateContentExtent). */
	int writtenLo[32];
	int writtenHi[32];
	int writtenValid[32];
	/* DAW upgrade */
	int followMode; /* 0=off 1=center 2=page */
	int keySig; /* -7..+7 (flats..sharps) */
	int showRollSplit; /* embed piano roll */
	int chordMode; /* sticky: pencil places full chord until unchecked */
	int chordType; /* ScChordType */
	int chordVoices; /* 2..5 */
	int patternMode; /* sticky: pencil places rhythm pattern until unchecked */
	int patternId; /* ScPatternId */
	int gridEmph; /* emphasize beat/bar lines */
	/* SSW-like edit */
	int pasteInsert;       /* 0=overwrite paste, 1=insert (shift later events) */
	int rulerDragOn;       /* 1 while dragging on sticky ruler for all-part select */
	uint32_t rulerT0, rulerT1;
	int markerSolidTrack;  /* track with solid marker line; -1 = none (dotted only) */
	int selRangeValid;     /* 1 if selRangeT0/T1 from marquee/ruler expansion */
	uint32_t selRangeT0, selRangeT1;
	int selRangeAllParts;  /* 1 = ruler / all-part blank-insert scope */
};

/* Ticks in one measure from meter (4/4 → 4*PPQN, 7/8 → 7*(PPQN/2)). */
int ScStaffTicksPerMeasure(const ScStaffUi* u);
int ScStaffBeatTicks(int denom);
int ScStaffMeterTicksPerMeasure(int numer, int denom);
void ScStaffMeterAtTick(const ScEvent* ev, int evCount, uint32_t tick,
	int defNumer, int defDenom, int* outNumer, int* outDenom);
uint32_t ScStaffSnapToBarTick(const ScEvent* ev, int evCount, uint32_t tick,
	int defNumer, int defDenom);
/* 1始まり小節・拍。outRem は拍内の余り tick。 */
void ScStaffBarBeatFromTick(const ScEvent* ev, int evCount, uint32_t tick,
	int defNumer, int defDenom, int* outBar, int* outBeat, int* outRem);
uint32_t ScStaffTickFromBar(const ScEvent* ev, int evCount, int bar1,
	int defNumer, int defDenom);
uint32_t ScStaffLastContentTick(const ScEvent* ev, int evCount);
void ScStaffScrollTickIntoView(ScStaffUi* u, const ScEvent* ev, int evCount,
	uint32_t tick, int viewW);
/* キャプション帯を Invalidate しない（アクリルタイトル文字のちらつき防止）。 */
void ScStaffInvalidateBelowCaption(CWnd* w);
void ScStaffPresentNoActivate(CWnd* w);
void ScStaffCaptionPaintThenExclude(CDC& dc, HWND h);
void ScStaffSetWndTextIfChanged(CWnd* w, LPCWSTR text);
/* 親の塗りがツールバー子を消さないよう、子 HWND をクリップから外す。 */
void ScStaffExcludeChildWindows(CDC& dc, CWnd* parent);
/* キャプション帯の子（最小/閉じる）は触らず、本文の CCustom 子を不透明に立て直す。 */
void ScStaffForceOpaqueKids(CWnd* parent);
/* キャプションより下・譜面より上の chrome を子ごと再描画（透過抜け対策）。 */
void ScStaffRepaintChrome(CWnd* w, int bodyTop);
/* キャプション帯に触れず body だけ Invalidate（再生ヘッド・編集通知用）。 */
void ScStaffInvalidateBodyRect(CWnd* w, const CRect& body);
void ScStaffDrawTimeSignature(CDC& dc, int cx, int staffTop, int gap, int numer, int denom, COLORREF col);
void ScStaffSetMeter(ScStaffUi* u, int numer, int denom);
/* Apply tick-0 clef / drum-part from the score into u->clef[] / clefAuto[]. */
void ScStaffApplyDocClef(ScStaffUi* u, const ScEvent* ev, int n);
/* Auto: no notes→G, only <C4→F, only ≥C4→G, mixed→grand. Locked tracks unchanged. */
void ScStaffRefreshAutoClefs(ScStaffUi* u, const ScEvent* ev, int n);
/* Cycle Auto→G→F→G+F→Dr→Auto (SSG skips Dr). Returns 1 if the track is auto afterwards. */
int ScStaffCycleClefChip(ScStaffUi* u, int track);
int ScStaffDropKindAt(ScEvent* ev, int* n, int kind, int ch, uint32_t tick);
int ScStaffDropKindOnCh(ScEvent* ev, int* n, int kind, int ch);

int ScStaffLineGap(const ScStaffUi* u);
int ScStaffH(const ScStaffUi* u); /* one 5-line staff height */
int ScStaffLedgerPad(const ScStaffUi* u, int track); /* max(above,below) — prefer Above/Below */
int ScStaffLedgerPadAbove(const ScStaffUi* u, int track);
int ScStaffLedgerPadBelow(const ScStaffUi* u, int track);
int ScStaffRowStaffTop(const ScStaffUi* u, int track, int rowTop);
/* Y where note ledger/staff begins (below Tone/Exc gauge + part bands). */
int ScStaffRowNoteAreaTop(const ScStaffUi* u, int track, int rowTop);
int ScStaffGlobalTempoBandH(const ScStaffUi* u);
int ScStaffGridHeaderH(const ScStaffUi* u);
int ScStaffGridBodyTop(int gridTop, const ScStaffUi* u);
int ScStaffPartBandHeightPx(const ScStaffUi* u, int track, int band);
int ScStaffPartBandsH(const ScStaffUi* u, int track);
int ScStaffPartBandToStripKind(int band);
const wchar_t* ScStaffPartBandName(int band);
const wchar_t* ScStaffPartBandMmlHint(int band);
int ScStaffRowH(const ScStaffUi* u, int track); /* visible row incl. grand / stub */
int ScStaffStripTotalH(const ScStaffUi* u);
int ScStaffStripLaneHeightPx(const ScStaffUi* u, int lane);
const wchar_t* ScStaffStripHeightName(int hgt);
int ScStaffStripKindBipolar(int kind);
int ScStaffStripKindFromCc(int cc);
int ScStaffStripKindIsFx(int kind);
int ScStaffStripFxKind(int slot0to1, int paramIndex);
int ScStaffStripKindComboCount(int part1to32);
int ScStaffStripKindComboItem(int part1to32, int index, wchar_t* name, int nameCch);
/* Hear the value under the pen: insert-FX param, channel/poly aftertouch. */
void ScStaffLiveTouchStrip(int part0, int kind, int value0to127);
void ScStaffLoadStripPrefsFromSave(ScStaffUi* u);
void ScStaffSaveStripPrefsToSave(const ScStaffUi* u);
int ScStaffClampNote(int noteMidi);
int ScStaffHTrack(const ScStaffUi* u, int track); /* taller for OPNA RHY */

void ScStaffUiInit(ScStaffUi* u, int trackCount, int isFm);
/* 再生線を除いた譜面の絵。スクロールや音符が同じなら使い回す。 */
uint64_t ScStaffViewKey(const ScStaffUi* u, const ScEvent* ev, int evCount,
	int w, int h, int curTrack, int isFm);
int ScViewCacheBegin(void* owner, int slot, HDC ref, int w, int h, uint64_t key, HDC* memOut);
void ScViewCacheCommit(void* owner, int slot, uint64_t key);
void ScViewCacheBlit(void* owner, int slot, HDC dst, int x, int y, int w, int h);
void ScStaffPaintTransportBar(CDC& dc, const CRect& grid, const ScStaffUi* u,
	const ScEvent* ev, int evCount);
int ScStaffIsOpnaRhythmTrack(int isFm, int track); /* FM ch7 / track index 6 */
int ScStaffIsFmSsgTrack(int isFm, int track);      /* FM ch4-6 / track index 3-5 */
/* Live pointer / hover line for status bar (ch, note, tick). Returns 1 if out filled. */
int ScStaffFormatPointerStatus(const ScStaffUi* u, const ScEvent* ev, int evCount,
	int isFm, const CRect& grid, CPoint pt, wchar_t* out, size_t outCch);
void ScStaffRecomputePlaceDur(ScStaffUi* u);
int ScStaffPlaceQuant(const ScStaffUi* u);
int ScStaffMidiNoteY(int noteMidi, int staffTop, int lineGap);
int ScStaffYToMidiNote(int y, int staffTop, int lineGap);
int ScStaffMidiNoteYClef(int noteMidi, int staffTop, int lineGap, int clefBass);
int ScStaffYToMidiNoteClef(int y, int staffTop, int lineGap, int clefBass);
/* clef[]: 0=G 1=F 2=grand 3=drum — grand uses C4 split (MIDI 60);
   drum uses C1 (36) as staff bottom for kit / Groove Agent range */
int ScStaffMidiNoteYTrack(const ScStaffUi* u, int track, int staffTop, int noteMidi,
	uint32_t atTick = 0, const ScEvent* ev = NULL, int evCount = 0);
int ScStaffYToMidiNoteTrack(const ScStaffUi* u, int track, int staffTop, int y,
	uint32_t atTick = 0, const ScEvent* ev = NULL, int evCount = 0);
/* Ottava (8va/8vb/16/32): active signed octave shift at tick (+1 = 8va). Score display only. */
int ScStaffOttavaOctaves(const ScEvent* ev, int evCount, int ch, uint32_t tick);
const wchar_t* ScStaffOttavaLabel(int octaves); /* "8va" / "8vb" / "16va" / … / "loco" */
int ScStaffSoundingToWritten(int soundingMidi, int octaves);
int ScStaffWrittenToSounding(int writtenMidi, int octaves);
/* Sounding MIDI of note event; written = sounding − 12*ottava(at note tick). */
int ScStaffEvSoundingMidi(const ScEvent& e, int isFm, int tr);
int ScStaffEvWrittenMidi(const ScEvent* ev, int evCount, const ScEvent& e, int isFm, int tr);
/* 拍子・音部・オクターブの位置表を捨てる。途中挿入で tick がずれても、次の描画で組み直す。 */
void ScStaffLayoutTouch(void);
int ScStaffBarHasLayoutZone(const ScEvent* ev, int evCount, uint32_t barTick);
int ScStaffLayoutPrefixPx(const ScEvent* ev, int evCount, uint32_t tick, const ScStaffUi* u);
int ScStaffScoreContentWidthPx(const ScStaffUi* u, const ScEvent* ev, int evCount, uint32_t contentTicks);
int ScStaffClefModeAt(const ScStaffUi* u, int track, uint32_t tick, const ScEvent* ev, int evCount);
int ScStaffKeySigAtTick(const ScEvent* ev, int evCount, uint32_t tick, int defKey);
int ScStaffIsInLayoutZone(const CRect& grid, const ScStaffUi* u, const ScEvent* ev, int evCount, CPoint pt);
int ScStaffTickToX(uint32_t tick, int scrollX, int gridLeft, int pxBeat,
	const ScStaffUi* u = NULL, const ScEvent* ev = NULL, int evCount = 0);
uint32_t ScStaffXToTick(int x, int scrollX, int gridLeft, int pxBeat, int quantTicks,
	const ScStaffUi* u = NULL, const ScEvent* ev = NULL, int evCount = 0);
void ScStaffPaintTracks(CDC& dc, const CRect& rc, const ScStaffUi* u, int curTrack,
	const ScEvent* ev, int evCount);
void ScStaffPaintStaves(CDC& dc, const CRect& grid, const ScStaffUi* u,
	const ScEvent* ev, int evCount, int isFm, int curTrack, int docTempoT);
void ScStaffPaintStrip(CDC& dc, const CRect& rc, const ScStaffUi* u);
int ScStaffHitTrack(const CRect& trackRc, const ScStaffUi* u, CPoint pt);
/* Returns track index or -1; *outZone = SC_GAUGE_* when click is in Tone/Prog strip. */
int ScStaffHitGauge(const CRect& trackRc, const ScStaffUi* u, CPoint pt, int* outZone);
int ScStaffHitNote(const CRect& grid, const ScStaffUi* u, const ScEvent* ev, int evCount,
	int isFm, CPoint pt, int* outTrack);
/* SSW-style: hit Prog/Bank/Voice chip in the score strip above staff lines (not left track list). */
int ScStaffHitScoreCtrl(const CRect& grid, const ScStaffUi* u, const ScEvent* ev, int evCount,
	int isFm, CPoint pt, int* outTrack);
/* Hit |: :| Q J Ped. ＊ drawn through the staff (not only Tone-chip strip). */
int ScStaffHitStaffMark(const CRect& grid, const ScStaffUi* u, const ScEvent* ev, int evCount,
	int isFm, CPoint pt, int* outTrack);
/* Collect all staff marks under pt (outer→inner). Returns count written to outIdx[]. */
int ScStaffCollectStaffMarksAt(const CRect& grid, const ScStaffUi* u, const ScEvent* ev, int evCount,
	int isFm, CPoint pt, int* outIdx, int maxOut);
/* Same-tick stack index among same kind+ch (0=first). Used to offset draw/hit. */
int ScStaffMarkStackIndex(const ScEvent* ev, int evCount, int idx);
/* 1 = loop/jump/pedal mark kinds erasable via tool / Delete / context menu. */
int ScStaffIsStaffMarkKind(uint8_t kind, int isFm);
/* 1 = point is in the per-track Prog/control strip above staff (no note pencil there). */
int ScStaffPtInScoreCtrlStrip(const CRect& grid, const ScStaffUi* u, CPoint pt, int* outTrack);
/* Part enable (visible[]): auto-detect used MIDI/FM parts, apply saved bitmask, pack mask. */
int ScStaffMidiChInUse(const ScMidiDoc* d, const ScEvent* ev, int evCount, int ch);
int ScStaffFmChInUse(const ScFmDoc* d, const ScEvent* ev, int evCount, int ch);
void ScStaffAutoEnableUsedParts(ScStaffUi* u, const ScMidiDoc* md, const ScFmDoc* fd,
	const ScEvent* ev, int evCount);
void ScStaffApplyPartMask(ScStaffUi* u, unsigned partMask);
unsigned ScStaffPackPartMask(const ScStaffUi* u);
void ScStaffRefreshPartEnabled(ScStaffUi* u, const ScMidiDoc* md, const ScFmDoc* fd,
	const ScEvent* ev, int evCount, unsigned savedMask);
int ScStaffIsExtendedChannelView(const ScStaffUi* u);
void ScStaffSetChannelView16(ScStaffUi* u);
void ScStaffSetChannelViewAll(ScStaffUi* u);
void ScStaffCommitMarker(ScStaffUi* u, uint32_t tick);
void ScStaffMoveMarkerToX(ScStaffUi* u, const CRect& grid, const ScEvent* ev, int evCount, int x);
void ScStaffRevealTrack(ScStaffUi* u, int track, int viewH);
int ScStaffHitPartEnable(const CRect& trackRc, const ScStaffUi* u, CPoint pt, int* outTrack);
int ScStaffHitPartFold(const CRect& trackRc, const ScStaffUi* u, CPoint pt, int* outTrack);
/* kind: -1 whole channel, 0 Tone, 1 Exc/RPN, 2+ = part-band index. 1 = a fold control was hit. */
int ScStaffHitFoldTarget(const CRect& trackRc, const CRect& grid, const ScStaffUi* u, CPoint pt, int* outTrack, int* outKind);
void ScStaffToggleFold(ScStaffUi* u, int track, int kind);
void ScStaffFoldUnused(ScStaffUi* u, const ScEvent* ev, int evCount);
void ScStaffSetAllFolded(ScStaffUi* u, int folded);
void ScStaffApplyDefaultOpen(ScStaffUi* u);
int ScStaffGaugeH(const ScStaffUi* u, int track);
int ScStaffPartBandShownH(const ScStaffUi* u, int track, int band);
void ScStaffMuteSoloRects(const CRect& trackRc, int rowTop, CRect* mRc, CRect* sRc);
/* 0 = miss, 1 = M chip, 2 = S chip. */
int ScStaffHitMuteSolo(const CRect& trackRc, const ScStaffUi* u, CPoint pt, int* outTrack);
/* Hit Tone lane (0) or Exc/SysEx lane (1) on staff grid or left track Tone/Prog gauge bands. */
int ScStaffHitToneExcLane(const CRect& grid, const ScStaffUi* u, CPoint pt, int* outTrack, int* outLane,
	const CRect* trackCol = NULL);
uint32_t ScStaffMarkerTickAtGridX(const CRect& grid, const ScStaffUi* u, const ScEvent* ev, int evCount, int x);
/* Move red-bar marker to click X when in Tone/Exc bands (track column maps X onto grid). */
int ScStaffSnapMarkerToToneExcClick(const CRect& grid, const CRect& trackCol,
	ScStaffUi* u, const ScEvent* ev, int evCount, CPoint pt, int* outTrack);
int ScStaffHitRulerTick(const CRect& grid, const ScStaffUi* u, CPoint pt, uint32_t* outTick,
	const ScEvent* ev = NULL, int evCount = 0);
void ScStaffEnsureStripFromDoc(ScStaffUi* u, const ScEvent* ev, int evCount, int track);
void ScStaffEnsureGlobalTempoFromDoc(ScStaffUi* u, const ScEvent* ev, int evCount, int defBpm);
void ScStaffEnsurePartBandFromDoc(const ScStaffUi* u, const ScEvent* ev, int evCount, int track, int band, uint8_t* out);
void ScStaffApplyGlobalTempoToDoc(ScMidiDoc* d, const ScStaffUi* u);
void ScStaffApplyGlobalTempoToDocFm(ScFmDoc* d, const ScStaffUi* u);
void ScStaffApplyPartBandToDoc(ScMidiDoc* d, int track, int band, const uint8_t* strip, const ScStaffUi* u);
void ScStaffApplyPartBandToDocFm(ScFmDoc* d, int track, int band, const uint8_t* strip, const ScStaffUi* u);
void ScStaffLoadBandPrefsFromSave(ScStaffUi* u);
void ScStaffSaveBandPrefsToSave(const ScStaffUi* u);
int ScStaffHasBandEditing(const ScStaffUi* u);
void ScStaffBandFillRange(uint8_t* buf, int colMax, int c0, int v0, int c1, int v1, int vmin, int vmax);
void ScStaffBandFillCurve(uint8_t* buf, int colMax, int c0, int v0, int c1, int v1, int vmin, int vmax);
void ScStaffBandDragStroke(ScStaffUi* u, uint8_t* buf, int anchorCol, int anchorVal, int col, int val, int isTempo);
/* Last column (inclusive) of a flat segment starting at colStart. */
int ScStaffBandSegmentEndCol(const uint8_t* buf, int colMax, int colStart);
/* Replace flat segment at colStart with newVal (until next tempo/CC breakpoint). */
void ScStaffBandFillHoldSegment(uint8_t* buf, int colMax, int colStart, int newVal, int vmin, int vmax);
void ScStaffApplyTempoAtMarker(ScMidiDoc* d, ScStaffUi* u, const ScEvent* ev, int evCount, uint32_t markerTick, int bpm);
void ScStaffApplyTempoAtMarkerFm(ScFmDoc* d, ScStaffUi* u, const ScEvent* ev, int evCount, uint32_t markerTick, int bpm);
int ScStaffHitGlobalTempoBand(const CRect& grid, const ScStaffUi* u, CPoint pt, int* outCol, int* outBpm,
	const ScEvent* ev = NULL, int evCount = 0);
int ScStaffHitPartBand(const CRect& grid, const ScStaffUi* u, CPoint pt, int* outTrack, int* outBand, int* outCol, int* outVal,
	const ScEvent* ev = NULL, int evCount = 0);
int ScStaffBandColValFromPt(const CRect& grid, const ScStaffUi* u, int track, int band, int isTempo, CPoint pt, int* outCol, int* outVal,
	const ScEvent* ev = NULL, int evCount = 0);
int ScStaffHitStrip(const CRect& stripRc, const ScStaffUi* u, CPoint pt, int* outLane, int* outCol, int* outVal);
void ScStaffApplyStripToDocMidi(ScMidiDoc* d, int track, const ScStaffUi* u);
void ScStaffApplyStripToDocFm(ScFmDoc* d, int track, const ScStaffUi* u);
/* Strip column grid: step = 1/4..1/64 note (PPQN .. PPQN/16). */
int ScStaffStripStepTicks(const ScStaffUi* u);
int ScStaffStripColCount(const ScStaffUi* u);
int ScStaffStripTickToCol(const ScStaffUi* u, uint32_t tick);
uint32_t ScStaffStripColToTick(const ScStaffUi* u, int col);
void ScStaffNormalizeStripStep(ScStaffUi* u);
int ScStaffVisibleLaneStaffTop(const CRect& grid, const ScStaffUi* u, int track);
int ScStaffTrackRowTop(const CRect& trackRc, const ScStaffUi* u, int track);
int ScStaffContentHeight(const ScStaffUi* u);

int ScStaffBpmFromTempoT(int tempoT);
int ScStaffTempoTFromBpm(int bpm);
int ScStaffStripKindEmitMml(const ScEvent& e, wchar_t* out, int outCch);
double ScStaffSecFromTick(uint32_t tick, int tempoT);
uint32_t ScStaffTickFromSec(double sec, int tempoT);
/* 譜面の試し再生先。未接続が初期。GS/XG は CRender に DLL があるとき全パートへ。 */
enum ScScoreOut : int {
	SC_OUT_NONE = 0,
	SC_OUT_GS = 1,
	SC_OUT_XG = 2,
	SC_OUT_FMMIDI = 3,
	SC_OUT_MAPPER = 4
};
extern "C" void ScStaffSetScoreOut(int route);
extern "C" int ScStaffScorePreviewOut(void);
/* 譜面プレビュー中だけ 1。kbsasami を FM MIDI（fmmidi）にする。 */
extern "C" int ScStaffScorePreviewForcesFm(void);
/* 1音だけ。FM MIDI / MIDI Mapper の音色確認。path は ogg_sasami_score_tone.mid。 */
int ScStaffAuditionRouteNote(int part1to32, int bankMsb, int bankLsb, int prog, int note, int velocity);

/* Bake already written: play as ephemeral temp (not added to playlist, selection unchanged). */
int ScStaffStartHostPreview(LPCTSTR path, const ScStaffUi* u, int tempoT);
/* Stop host preview (button / Space while the score owns it / dialog close). */
void ScStaffStopHostPreview(ScStaffUi* u);
/* 譜面の試し再生中だけ 1。MP の Space はここを止めて、本体の再生には流さない。 */
extern "C" void ScStaffPreviewBindStop(void (*fn)(void*), void* ctx);
extern "C" int ScStaffPreviewIsRunning(void);
/* モニタや再生描画から、開いている譜面の赤バーを進める。WM_TIMER が飢えても動く。 */
extern "C" void ScStaffSetPreviewPump(void (*fn)(void*), void* ctx);
extern "C" void ScStaffPumpOpenScorePreview(void);
extern "C" int ScStaffPreviewStopFromHost(void);
/* 試し再生が終わっていたら previewActive を下ろし、VST クリック試聴用の process() を再開。 */
int ScStaffPreviewFinished(ScStaffUi* u);
void ScStaffRestoreLiveAudioAfterPreview(void);
/* Live host play of baked score (mpw2/mpsmv/fpy). Prefer over wavout when VST-bound. */
int ScStaffPreviewViaHost(LPCTSTR builtPath, ScStaffUi* u, int tempoT);
/* Wavout built path → temp WAV → host play (score-local, from previewOriginTick). */
int ScStaffPreviewViaWavout(LPCTSTR builtPath, ScStaffUi* u, int tempoT);
/* Shift/copy events so marker becomes tick 0 (for from-red-bar wav preview). */
int ScStaffCopyEventsFromMarker(const ScEvent* src, int srcN, uint32_t marker,
	ScEvent* dst, int dstMax, int* outN);
/* Sync playhead from host clock; soft A-B loop. Returns 1 if UI should invalidate. */
int ScStaffSyncPreviewPlayhead(ScStaffUi* u, int tempoT);
int ScStaffSyncPreviewPlayheadEx(ScStaffUi* u, int tempoT, const ScEvent* ev, int evCount);
/* Unified smooth follow-scroll (mode 1: continuous glide, mode 2: clean page turn). */
void ScStaffApplyFollowScrollSmooth(ScStaffUi* u, const ScEvent* ev, int evCount);
/* Append EQ band event into command-roll prompt text and auto-ON (UI need not be open). */
int ScStaffWriteCmdRollEq(double t0Sec, double t1Sec, int bandVal0, int bandVal1);

void ScStaffDrawNoteGlyph(CDC& dc, const CRect& rc, int durTicks, int rest, int selected);
void ScStaffDrawPalCell(CDC& dc, const CRect& rc, int selected);
void ScStaffDrawPalRadioCell(CDC& dc, const CRect& rc, const wchar_t* label, int selected);
void ScStaffDrawPalRadioRow(CDC& dc, const CRect& rc, const wchar_t* label, int selected, int hot);
void ScStaffDrawPalTab(CDC& dc, const CRect& rc, const wchar_t* label, int selected);
const wchar_t* ScStaffKeySigName(int keySig);
const wchar_t* ScStaffKeySigMajorName(int keySig);
const wchar_t* ScStaffKeySigMinorName(int keySig);
int ScStaffKeySigPixelWidth(int keySig);
int ScStaffMarginPixelWidth(int clefMode, int keySig, int drawMeter);
int ScStaffClefMarginPx(const ScStaffUi* u, const ScEvent* ev, int evCount);
int ScStaffGridLeftPx(int gridLeftEdge, const ScStaffUi* u, const ScEvent* ev, int evCount);
void ScStaffPaintKeySignature(CDC& dc, int x0, int staffTop, int gap, int staffH, int clefMode, int keySig);
void ScStaffDrawMarginKeyAndMeter(CDC& dc, int marginLeft, int staffTop, int gap, int staffH,
	int clefMode, int keySig, int meterN, int meterD, COLORREF col);
void ScStaffDrawLayoutPreview(CDC& dc, const CRect& rc, int clefMode, int keySig, int meterN, int meterD);
void ScStaffTimeSigOrigin(int clefMode, int staffTop, int staffH, int gap, int keySig, int gridLeft, int* outX, int* outY);
void ScStaffDrawNoteGlyphPal(CDC& dc, const CRect& rc, int durTicks, int rest, int selected, int accidental);
int ScStaffMeterFromPalCmd(int cmdId, int* numer, int* denom);
/* One call for note or rest: shape follows durTicks (PPQN ticks). */
void ScStaffDrawSymbol(CDC& dc, int x, int y, int durTicks, int rest, COLORREF col, int selected, int stemUp);
/* accidental: -1 flat, 0 none/natural glyph omitted, +1 sharp — drawn left of head/rest. */
void ScStaffDrawSymbolEx(CDC& dc, int x, int y, int durTicks, int rest, COLORREF col,
	int selected, int stemUp, int accidental);
void ScStaffDrawRestGlyph(CDC& dc, int x, int y, int durTicks, COLORREF col);
HCURSOR ScStaffCreateBlankCursor(void);

typedef struct ScStaffDrawCursors {
	HCURSOR pencil;
	HCURSOR line;
	HCURSOR curve;
} ScStaffDrawCursors;
void ScStaffDrawCursorsInit(ScStaffDrawCursors* c);
void ScStaffDrawCursorsFree(ScStaffDrawCursors* c);
HCURSOR ScStaffDrawCursorPick(const ScStaffDrawCursors* c, int stripDraw);
/* 1=tempo 2=part band 3=bottom strip; for cursor / band-edit priority. */
int ScStaffPtInBandEditZone(const CRect& grid, const CRect& stripRc, const ScStaffUi* u, CPoint pt,
	const ScEvent* ev, int evCount);
const wchar_t* ScStaffStripKindName(int kind);
const wchar_t* ScStaffStripKindNameFm(int kind); /* FM score strip combo labels */
const wchar_t* ScStaffStripKindNameJp(int kind); /* alias → localized name */
const wchar_t* ScStaffStripDrawModeName(int mode); /* ScStripDraw */
const wchar_t* ScStaffStripLanesLabel(int lanes); /* 0..SC_STRIP_LANES_MAX */
const wchar_t* ScStaffToolName(int tool);
/* Fill bottom help bar from topic + current tool/strip state. */
void ScStaffFormatHelpBar(wchar_t* out, int cch, const ScStaffUi* u, int isFm, int curPart);
/* 1-7 length, period dotted, R rest, or bare arrows. Ctrl keys are not included. */
int ScStaffWantsScoreKey(UINT nChar, int ctrl);
/* Applies a duration key. Returns 1 when the key was consumed. */
int ScStaffTryDurationKey(ScStaffUi* u, UINT nChar);
void ScStaffFormatDurationStatus(wchar_t* out, int cch, const ScStaffUi* u);
/* Flat toolbar button: icon + label must both fit or the label is dropped. */
int ScChromeButtonWidth(CWnd* w, int minW, int maxW);
void ScStaffSavePartStrip(ScStaffUi* u, int part);
void ScStaffLoadPartStrip(ScStaffUi* u, int part);

void ScStaffUpdateContentExtent(ScStaffUi* u, const ScEvent* ev, int evCount);
int ScStaffScrollTrackW(void);
int ScStaffScrollTrackH(void);
int ScStaffScrollGutterW(void);
int ScStaffScrollGutterH(void);
void ScStaffZoomPxBeat(ScStaffUi* u, int delta);
void ScStaffZoomStaffScale(ScStaffUi* u, int delta);
/* Draw thick visible H/V scroll thumbs in reserved sb margins (SSW-like). */
void ScStaffPaintScrollThumbs(CDC& dc, const CRect& client, const CRect& body, const CRect& view,
	const ScStaffUi* u, int pageW, int pageH,
	const ScEvent* ev = NULL, int evCount = 0);
/* Hit-test scroll/zoom. 0=none 1=vert 2=horz 3=hZoom- 4=hZoom+ 5=vZoom- 6=vZoom+ */
int ScStaffHitScroll(const CRect& client, const CRect& body, const CRect& view, const ScStaffUi* u,
	int pageW, int pageH, CPoint pt, int* outPos,
	const ScEvent* ev = NULL, int evCount = 0);
BOOL ScStaffPtOnVertThumb(const ScStaffUi* u, int pageH, const CRect& client, const CRect& view, CPoint pt);
BOOL ScStaffPtOnHorzThumb(const ScStaffUi* u, int pageW, const CRect& client, const CRect& body,
	CPoint pt, const ScEvent* ev, int evCount);
int ScStaffMapVertScrollJump(const ScStaffUi* u, int pageH, const CRect& client, const CRect& view, int ptY);
int ScStaffMapVertScrollDrag(const ScStaffUi* u, int pageH, const CRect& client, const CRect& view,
	int ptY, int anchorY, int scroll0);
int ScStaffMapHorzScrollJump(const ScStaffUi* u, int pageW, const CRect& client, const CRect& body,
	int ptX, const ScEvent* ev, int evCount);
int ScStaffMapHorzScrollDrag(const ScStaffUi* u, int pageW, const CRect& client, const CRect& body,
	int ptX, int anchorX, int scroll0, const ScEvent* ev, int evCount);

/* Multi-select / clipboard helpers */
void ScStaffSelClear(ScStaffUi* u);
void ScStaffSelAdd(ScStaffUi* u, int evIdx);
void ScStaffSelRemove(ScStaffUi* u, int evIdx);
int ScStaffSelHas(const ScStaffUi* u, int evIdx);
void ScStaffSelSetPrimary(ScStaffUi* u, int evIdx);
int ScStaffSelCopy(const ScEvent* ev, int evCount, const ScStaffUi* u, ScEvent* out, int outMax, uint32_t* outBaseTick);
int ScStaffSelPaste(ScEvent* ev, int* evCount, int evMax, const ScEvent* clip, int clipN, uint32_t baseTick, int trackDelta);
int ScStaffSelDelete(ScEvent* ev, int* evCount, ScStaffUi* u);
int ScStaffTieSelected(ScEvent* ev, int evCount, ScStaffUi* u);
/* Strum & Ornaments (じゃらん・前打音・複前打音・グリッサンド・モルデント・トリル・ターン).
   Works on single notes, chords, and multi-note selections. */
enum ScStrumMode : int {
	SC_ORN_STRUM = 0,       /* ストラム（じゃらん 〰：和音の発音ずらし） */
	SC_ORN_GRACE1 = 1,      /* 前打音（単前打音） */
	SC_ORN_GRACE2 = 2,      /* 複前打音（2音装飾） */
	SC_ORN_GLISS = 3,       /* グリッサンド（駆け上がり／駆け下がり） */
	SC_ORN_MORDENT_UP = 4,  /* 上モルデント（〰 主→上→主） */
	SC_ORN_MORDENT_DN = 5,  /* 下モルデント（〰 主→下→主） */
	SC_ORN_TRILL = 6,       /* トリル（tr 〰 高速交互） */
	SC_ORN_TURN = 7,        /* ターン（∽ 上→主→下→主） */
	SC_ORN_CHORD_ROLL = 8,  /* 単音→じゃらん和音（〰 アルペジオ展開） */
	SC_ORN_COUNT
};
struct ScStrumOpt {
	int stepTicks; /* 2..24 (step / grace / trill speed) */
	int dir;       /* 0=low->high / up, 1=high->low / down, 2=alternate / wrap */
	int velPct;    /* -20..+20 */
	int keepLen;   /* strum: 0=keep end, 1=keep len; grace/gliss: 0=on-beat, 1=pre-beat */
	int mode;      /* ScStrumMode */
	int interval;  /* semitone interval (grace/mordent/trill/turn) or preset idx (gliss/chord roll) */
};
struct ScStrumNote {
	int pitch;
	int vel;
	uint16_t dur;
};
int ScStaffTempoBpmAt(const ScEvent* ev, int evCount, uint32_t tick);
/* First selected group (chord or single note), pitch-low to pitch-high.
   chordCount = simultaneous chords selected; noteCountOut (optional) = total selected notes. */
int ScStaffStrumPreviewNotes(const ScEvent* ev, int evCount, const ScStaffUi* u,
	ScStrumNote* out, int cap, int* chordCount, int* noteCountOut = nullptr);
int ScStaffStrumSelected(ScEvent* ev, int* evCount, int evMax, ScStaffUi* u, const ScStrumOpt* opt, int apply);
int ScStaffCopyMeasure(const ScEvent* ev, int evCount, int track, uint32_t measTicks, int measIndex, int allTracks,
	ScEvent* out, int outMax, uint32_t* outBaseTick);
void ScStaffPaintMarquee(CDC& dc, const ScStaffUi* u);
/* Palette vib/trem/pan/porta at red bar. Returns 1 if doc changed. */
int ScStaffAskAndPlaceSoftFx(CWnd* owner, ScEvent* ev, int* n, uint32_t tick, int ch,
	int palCmd, int stack, int eraser);

/* SSW-like edit helpers */
int ScStaffIsNoteLike(uint8_t kind, int isFm);
int ScStaffIsCtrlAttachKind(uint8_t kind, int isFm);
uint32_t ScStaffEvEndTick(const ScEvent& e);
int ScStaffNotePitchKey(const ScEvent& e, int isFm, int tr);
void ScStaffExpandSelToFullNotes(ScEvent* ev, int evCount, ScStaffUi* u, int isFm,
	uint32_t* ioT0, uint32_t* ioT1, int trackFilter /* -1=all */);
int ScStaffSelectInRect(const CRect& grid, ScStaffUi* u, const ScEvent* ev, int evCount, int isFm,
	const CRect& r, int expandFull);
int ScStaffSelectTickRange(ScStaffUi* u, const ScEvent* ev, int evCount, int isFm,
	uint32_t t0, uint32_t t1, int trackFilter /* -1=all */);
int ScStaffSelAddTieChain(ScEvent* ev, int evCount, ScStaffUi* u, int seedIdx, int isFm);
int ScStaffSelMoveBy(ScEvent* ev, int* evCount, ScStaffUi* u, int dTick, int dSemi, int isFm);
int ScStaffSelCopyEx(const ScEvent* ev, int evCount, const ScStaffUi* u, int isFm,
	ScEvent* out, int outMax, uint32_t* outBaseTick, uint32_t* outSpan);
int ScStaffSelPasteEx(ScEvent* ev, int* evCount, int evMax, ScStaffUi* u, int isFm,
	const ScEvent* clip, int clipN, uint32_t baseTick, uint32_t clipSpan, int insertMode);
/* Insert empty time equal to current selection/range; shift later events (no rests).
   all-parts when selRangeAllParts; otherwise channels in selection (or markerSolidTrack). */
int ScStaffInsertBlankRange(ScEvent* ev, int evCount, ScStaffUi* u);
void ScStaffShrinkContentIfNeeded(ScStaffUi* u, const ScEvent* ev, int evCount);
void ScStaffEnterSelectTool(ScStaffUi* u); /* pencil→select, clear hover/marquee */
int ScStaffNoteHasFx(const ScEvent* ev, int evCount, int noteIdx, int isFm, int* outPitch, int* outPan, int* outVol, int* outExpr);
