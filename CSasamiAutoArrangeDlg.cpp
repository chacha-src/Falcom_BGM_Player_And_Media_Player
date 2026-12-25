#include "stdafx.h"
#include "ogg.h"
#include "CSasamiAutoArrange.h"
#include "CCustomControl.h"
#include "SaaGraphBook.h"
#include <math.h>

extern "C" int ScStaffPreviewIsRunning(void);

namespace {

enum {
	WM_SAA_NODE_SEL = WM_APP + 77,
	IDC_SAA_LSTYLE = 4920,
	IDC_SAA_LPITCH = 4921,
	IDC_SAA_MODE_OVER = 4933,
	IDC_SAA_MODE_RW = 4934,
	IDC_SAA_LTARGET = 4935,
	IDC_SAA_LDRUM = 4936,
	IDC_SAA_LGROUP = 4939,
	IDC_SAA_LSECORDER = 4955,
	IDC_SAA_SECORDER = 4956,
	/* 選択ノード・インスペクタ（GDIグラフ直下に統合） */
	IDC_SAA_LNODEHDR = 4957,
	IDC_SAA_NBARS = 4958,
	IDC_SAA_NREP = 4959,
	IDC_SAA_NARR = 4960,
	IDC_SAA_NDARR = 4969,
	IDC_SAA_NFLOW = 4961,
	IDC_SAA_NFORM = 4962,
	IDC_SAA_NFORMVAL = 4963,
	IDC_SAA_LNBARS = 4964,
	IDC_SAA_LNREP = 4965,
	IDC_SAA_LNARR = 4966,
	IDC_SAA_LNDARR = 4970,
	IDC_SAA_LNFLOW = 4967,
	IDC_SAA_LNFORM = 4968,
	IDC_SAA_TGT_BASE = 5000,   /* +ch (0..31) */
	IDC_SAA_DRM_BASE = 5040,   /* +ch (0..31) */
	IDC_SAA_GRAPH = 4971,
	IDC_SAA_GRAPH_SAVE = 4972,
	IDC_SAA_GRAPH_LOAD = 4973,
	IDC_SAA_GRAPH_REN = 4974,
	IDC_SAA_GRAPH_DEL = 4975,
	/* Ch1 メロディ専用アレンジ（対象パート1チェック時有効） */
	IDC_SAA_LMELHARM = 4976,
	IDC_SAA_MELHARM = 4977,
	IDC_SAA_LMELOCT = 4978,
	IDC_SAA_MELOCT = 4979,
	IDC_SAA_LMELHCH = 4980,
	IDC_SAA_MELHCH = 4981,
	IDC_SAA_LMELSTATE = 4982,
	IDC_SAA_MELRHYTHM = 4983
};

/* ============================================================================
   構成順＋ノード別編曲パラメータの自由ノードキャンバス (GDI)。
   ・上部ツールバーに「メロディ音量」「メロディピッチ」「既定」「クリア」
   ・左パレット(イントロ/本体/間奏/エンディング)からドラッグ配置
   ・各ノードが個別に 小節数 / 回数 / アレンジA〜P / 形式(伴奏⇔BGM) / 曲の運び を保持
   ・カード右端の○から別カードへドラッグして曲線矢印で接続（右クリックで削除）
   ・1本の矢印は直列。同じカードから複数本出ると、その先は同時にミックスされる
   ・戻る線（本体→ループ→本体 など）は永久ループになるので繋がらない
   ・選択中ノードをゴールド枠で強調し、直下のインスペクタバーと双方向同期
   ============================================================================ */
class CSecGraphCanvas : public CWnd
{
public:
	enum {
		MAXN = 32, MAXE = 64,
		CARD_W = 214, LOOP_W = 72, CARD_H = 74, PORT_R = 7,
		PAL_W = 98, PAL_H = 30,
		TOP_H = 30, BOT_H = 24, PAL_X = 8, WORK_X = 116
	};
	struct SgNode {
		int kind;
		int x, y;
		int bars;     /* 1ループ小節数 (1..64) */
		int repeat;   /* 繰り返し回数 (1..8) */
		int arrange;  /* アレンジ A..P (0..15) */
		int drumArr;  /* ドラム専用 D.Arr A..P (0..15) */
		int form;     /* 形式 0(伴奏)..100(BGM) */
		int melFlow;  /* 曲の運び ScMelFlow (0..7) */
	};
	struct SgEdge { int a, b; };

	CSecGraphCanvas()
		: m_nNode(0), m_nEdge(0), m_mode(0), m_active(-1), m_selected(0), m_hoverNode(-1), m_dx(0), m_dy(0)
		, m_melVol(0), m_melPitch(0), m_font(NULL)
	{
		m_mouse.x = m_mouse.y = 0;
		SeedDefault();
	}

	BOOL Create(const RECT& rect, CWnd* parent, UINT id) {
		LPCTSTR cls = AfxRegisterWndClass(CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW,
			::LoadCursor(NULL, IDC_ARROW), (HBRUSH)::GetStockObject(NULL_BRUSH), NULL);
		return CWnd::Create(cls, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, rect, parent, id);
	}
	void SetUiFont(CFont* f) { m_font = f; if (GetSafeHwnd()) Invalidate(FALSE); }
	int GetMelVol() const { return m_melVol; }
	int GetMelPitch() const { return m_melPitch; }
	int GetSelectedIdx() const { return (m_selected >= 0 && m_selected < m_nNode) ? m_selected : -1; }
	const SgNode* GetNode(int idx) const { return (idx >= 0 && idx < m_nNode) ? &m_node[idx] : NULL; }
	SgNode* GetNodeMut(int idx) { return (idx >= 0 && idx < m_nNode) ? &m_node[idx] : NULL; }
	int GetNodeCount() const { return m_nNode; }
	void CaptureGraph(SaaGraphPreset* p) const {
		if (!p) return;
		memset(p, 0, sizeof(*p));
		int n = m_nNode;
		if (n < 0) n = 0;
		if (n > SAA_GRAPH_NODES) n = SAA_GRAPH_NODES;
		int e = m_nEdge;
		if (e < 0) e = 0;
		if (e > SAA_GRAPH_EDGES) e = SAA_GRAPH_EDGES;
		p->nNode = n;
		p->nEdge = e;
		p->melVol = m_melVol ? 1 : 0;
		p->melPitch = m_melPitch ? 1 : 0;
		p->selected = GetSelectedIdx();
		for (int i = 0; i < n; i++) {
			const SgNode& nd = m_node[i];
			p->node[i].kind = nd.kind;
			p->node[i].x = nd.x;
			p->node[i].y = nd.y;
			p->node[i].bars = nd.bars;
			p->node[i].repeat = nd.repeat;
			p->node[i].arrange = nd.arrange;
			p->node[i].drumArr = nd.drumArr;
			p->node[i].form = nd.form;
			p->node[i].melFlow = nd.melFlow;
		}
		for (int i = 0; i < e; i++) {
			p->edge[i].a = m_edge[i].a;
			p->edge[i].b = m_edge[i].b;
		}
	}
	void ReplaceGraph(const SaaGraphPreset* p) {
		if (!p) return;
		int n = p->nNode;
		if (n < 0) n = 0;
		if (n > MAXN) n = MAXN;
		int e = p->nEdge;
		if (e < 0) e = 0;
		if (e > MAXE) e = MAXE;
		m_nNode = n;
		m_nEdge = e;
		for (int i = 0; i < n; i++) {
			SgNode& nd = m_node[i];
			nd.kind = p->node[i].kind;
			nd.x = p->node[i].x;
			nd.y = p->node[i].y;
			nd.bars = p->node[i].bars;
			nd.repeat = p->node[i].repeat;
			nd.arrange = p->node[i].arrange;
			nd.drumArr = p->node[i].drumArr;
			nd.form = p->node[i].form;
			nd.melFlow = p->node[i].melFlow;
		}
		for (int i = 0; i < e; i++) {
			m_edge[i].a = p->edge[i].a;
			m_edge[i].b = p->edge[i].b;
		}
		m_mode = 0;
		m_active = -1;
		m_hoverNode = -1;
		m_melVol = p->melVol ? 1 : 0;
		m_melPitch = p->melPitch ? 1 : 0;
		m_selected = p->selected;
		if (m_selected < 0 || m_selected >= m_nNode) m_selected = (m_nNode > 0) ? 0 : -1;
		if (GetSafeHwnd()) Invalidate(FALSE);
		NotifySelChanged();
	}

	void NotifySelChanged() {
		if (GetSafeHwnd() && GetParent())
			GetParent()->SendMessage(WM_SAA_NODE_SEL, (WPARAM)GetSelectedIdx(), 0);
	}

	static const wchar_t* KindName(int k) {
		switch (k) {
		case SC_SEC_INTRO: return LL14(L"イントロ", L"Intro", L"Intro", L"Intro", L"Intro", L"인트로", L"前奏", L"مقدمة", L"Вступл.", L"Intro", L"Intro", L"Intro", L"Intro", L"Giriş");
		case SC_SEC_BODY:  return LL14(L"本体", L"Body", L"Corps", L"Corpo", L"Cuerpo", L"본체", L"主体", L"متن", L"Основа", L"Hauptteil", L"Corpo", L"Body", L"Część", L"Gövde");
		case SC_SEC_INTER: return LL14(L"間奏", L"Interlude", L"Interlude", L"Interludio", L"Interludio", L"간주", L"间奏", L"فاصل", L"Проигрыш", L"Zwischensp.", L"Interlúdio", L"Tussensp.", L"Przerywnik", L"Ara");
		case SC_SEC_END:   return LL14(L"エンディング", L"Ending", L"Fin", L"Finale", L"Final", L"엔딩", L"结尾", L"خاتمة", L"Концовка", L"Schluss", L"Final", L"Einde", L"Koniec", L"Bitiş");
		case SC_SEC_LOOP:  return LL14(L"| ループ", L"| Loop", L"| Boucle", L"| Loop", L"| Bucle", L"| 루프", L"| 循环", L"| تكرار", L"| Цикл", L"| Loop", L"| Loop", L"| Lus", L"| Pętla", L"| Döngü");
		default:           return L"?";
		}
	}

	/* 開始ノードから矢印を辿って種別列・ノード詳細列を作る。 */
	int BuildSeq(uint8_t* out, int maxN, int* outIdx = NULL) const {
		if (m_nNode <= 0) return 0;
		int indeg[MAXN]; for (int i = 0; i < m_nNode; i++) indeg[i] = 0;
		for (int e = 0; e < m_nEdge; e++) if (m_edge[e].b >= 0 && m_edge[e].b < m_nNode) indeg[m_edge[e].b]++;
		int start = -1;
		for (int i = 0; i < m_nNode; i++) if (m_node[i].kind == SC_SEC_INTRO && indeg[i] == 0) { start = i; break; }
		if (start < 0) for (int i = 0; i < m_nNode; i++) if (indeg[i] == 0) { start = i; break; }
		if (start < 0) { start = 0; for (int i = 1; i < m_nNode; i++) if (m_node[i].x < m_node[start].x) start = i; }
		bool usedE[MAXE]; for (int e = 0; e < m_nEdge; e++) usedE[e] = false;
		int cur = start, n = 0;
		while (cur >= 0 && n < maxN && n < 32) {
			if (out) out[n] = (uint8_t)m_node[cur].kind;
			if (outIdx) outIdx[n] = cur;
			n++;
			int ne = -1;
			for (int e = 0; e < m_nEdge; e++) if (!usedE[e] && m_edge[e].a == cur) { ne = e; break; }
			if (ne < 0) break;
			usedE[ne] = true;
			cur = m_edge[ne].b;
		}
		return n;
	}

	int BuildNodeSeq(ScSecNodeOpt* out, int maxN) const {
		int idx[32];
		int n = BuildSeq(NULL, maxN < 32 ? maxN : 32, idx);
		for (int i = 0; i < n; i++) {
			const SgNode& nd = m_node[idx[i]];
			out[i].kind = (uint8_t)nd.kind;
			if (nd.kind == SC_SEC_LOOP) {
				out[i].bars = 0;
				out[i].repeat = 1;
				out[i].arrange = 0;
				out[i].drumArrange = 0;
				out[i].form = 0;
				out[i].melFlow = 0;
			} else {
				out[i].bars = (uint8_t)((nd.bars >= 1 && nd.bars <= 64) ? nd.bars : 16);
				out[i].repeat = (uint8_t)((nd.repeat >= 1 && nd.repeat <= 8) ? nd.repeat : 1);
				out[i].arrange = (uint8_t)(nd.arrange & 15);
				out[i].drumArrange = (uint8_t)(nd.drumArr & 15);
				out[i].form = (uint8_t)((nd.form >= 0 && nd.form <= 100) ? nd.form : 0);
				out[i].melFlow = (uint8_t)((nd.melFlow >= 0 && nd.melFlow < SC_MF_COUNT) ? nd.melFlow : 0);
			}
		}
		return n;
	}

	/* 開始カード。入次数 0 のイントロ、無ければ入次数 0、それも無ければ一番左。 */
	int FindStart() const {
		if (m_nNode <= 0) return -1;
		int indeg[MAXN];
		for (int i = 0; i < m_nNode; i++) indeg[i] = 0;
		for (int e = 0; e < m_nEdge; e++)
			if (m_edge[e].b >= 0 && m_edge[e].b < m_nNode) indeg[m_edge[e].b]++;
		for (int i = 0; i < m_nNode; i++)
			if (m_node[i].kind == SC_SEC_INTRO && indeg[i] == 0) return i;
		for (int i = 0; i < m_nNode; i++)
			if (indeg[i] == 0) return i;
		int start = 0;
		for (int i = 1; i < m_nNode; i++)
			if (m_node[i].x < m_node[start].x) start = i;
		return start;
	}
	/* 線でつながった一番大きな塊を曲にする。塊の中の入次数0はすべてスタート。
	   線の無いカードは別の曲なので混ぜない。戻りは代表のスタート。 */
	int CollectReach(uint8_t* reach) const {
		if (reach) for (int i = 0; i < MAXN; i++) reach[i] = 0;
		if (m_nNode <= 0) return -1;
		int indeg[MAXN];
		for (int i = 0; i < MAXN; i++) indeg[i] = 0;
		for (int e = 0; e < m_nEdge; e++)
			if (m_edge[e].b >= 0 && m_edge[e].b < m_nNode) indeg[m_edge[e].b]++;
		uint8_t seen[MAXN];
		for (int i = 0; i < MAXN; i++) seen[i] = 0;
		int bestN = 0, bestRoot = -1, bestIntro = 0, bestX = 0x7fffffff;
		uint8_t best[MAXN];
		for (int i = 0; i < MAXN; i++) best[i] = 0;
		for (int seed = 0; seed < m_nNode; seed++) {
			if (seen[seed]) continue;
			uint8_t comp[MAXN];
			for (int i = 0; i < MAXN; i++) comp[i] = 0;
			int q[MAXN], qh = 0, qt = 0, cnt = 0;
			q[qt++] = seed;
			seen[seed] = 1;
			comp[seed] = 1;
			cnt = 1;
			while (qh < qt) {
				int c = q[qh++];
				for (int e = 0; e < m_nEdge; e++) {
					int o = -1;
					if (m_edge[e].a == c) o = m_edge[e].b;
					else if (m_edge[e].b == c) o = m_edge[e].a;
					if (o < 0 || o >= m_nNode || seen[o]) continue;
					seen[o] = 1;
					comp[o] = 1;
					q[qt++] = o;
					cnt++;
				}
			}
			int hasIntro = 0, left = 0x7fffffff, root = -1;
			for (int i = 0; i < m_nNode; i++) {
				if (!comp[i] || indeg[i] != 0) continue;
				if (root < 0) root = i;
				if (m_node[i].kind == SC_SEC_INTRO) hasIntro = 1;
				if (m_node[i].x < left) left = m_node[i].x;
			}
			if (root < 0) root = seed;
			int better = 0;
			if (bestRoot < 0 || cnt > bestN) better = 1;
			else if (cnt == bestN && hasIntro > bestIntro) better = 1;
			else if (cnt == bestN && hasIntro == bestIntro && left < bestX) better = 1;
			if (!better) continue;
			bestN = cnt;
			bestRoot = root;
			bestIntro = hasIntro;
			bestX = left;
			for (int i = 0; i < MAXN; i++) best[i] = comp[i];
		}
		if (reach) for (int i = 0; i < MAXN; i++) reach[i] = best[i];
		return bestRoot;
	}
	/* from から矢印を辿って goal に届く。 */
	bool Reaches(int from, int goal) const {
		if (from < 0 || goal < 0 || from >= m_nNode || goal >= m_nNode) return false;
		if (from == goal) return true;
		int q[MAXN], qh = 0, qt = 0;
		uint8_t seen[MAXN];
		for (int i = 0; i < MAXN; i++) seen[i] = 0;
		q[qt++] = from;
		seen[from] = 1;
		while (qh < qt) {
			int c = q[qh++];
			for (int e = 0; e < m_nEdge; e++) {
				if (m_edge[e].a != c) continue;
				int d = m_edge[e].b;
				if (d < 0 || d >= m_nNode || seen[d]) continue;
				if (d == goal) return true;
				seen[d] = 1;
				q[qt++] = d;
			}
		}
		return false;
	}
	/* a→b を足すと a に戻れるなら永久ループ。 */
	bool WouldCycle(int a, int b) const {
		if (a < 0 || b < 0 || a == b) return true;
		int q[MAXN], qh = 0, qt = 0;
		uint8_t seen[MAXN];
		for (int i = 0; i < MAXN; i++) seen[i] = 0;
		q[qt++] = b;
		seen[b] = 1;
		while (qh < qt) {
			int c = q[qh++];
			if (c == a) return true;
			for (int e = 0; e < m_nEdge; e++) {
				if (m_edge[e].a != c) continue;
				int d = m_edge[e].b;
				if (d < 0 || d >= m_nNode || seen[d]) continue;
				if (d == a) return true;
				seen[d] = 1;
				q[qt++] = d;
			}
		}
		return false;
	}
	/* 循環、近道（すでに下流へ届いている）、上流と下流を同じカードへ重ねる線は繋がない。
	   並んだ枝が同じ次カードへ合流するのは許可する。 */
	bool BadConnect(int a, int b) const {
		if (WouldCycle(a, b)) return true;
		if (Reaches(a, b)) return true;
		for (int x = 0; x < m_nNode; x++) {
			if (x == b) continue;
			if (Reaches(b, x) && Reaches(a, x)) return true;
		}
		for (int e = 0; e < m_nEdge; e++) {
			if (m_edge[e].b != b) continue;
			int p = m_edge[e].a;
			if (p < 0 || p >= m_nNode) continue;
			if (Reaches(a, p) || Reaches(p, a)) return true;
		}
		return false;
	}
	/* 合流した枝の小節数を、その時点で一番長いものに揃える。あとから個別に変えてよい。 */
	void AlignJoinBars(int target) {
		if (target < 0 || target >= m_nNode) return;
		int mx = 0, ps[MAXN], np = 0;
		for (int e = 0; e < m_nEdge; e++) {
			if (m_edge[e].b != target) continue;
			int p = m_edge[e].a;
			if (p < 0 || p >= m_nNode || m_node[p].kind == SC_SEC_LOOP) continue;
			int bars = m_node[p].bars;
			int rep = m_node[p].repeat;
			if (bars < 1) bars = 1;
			if (bars > 64) bars = 64;
			if (rep < 1) rep = 1;
			if (rep > 8) rep = 8;
			int span = bars * rep;
			if (np < MAXN) ps[np++] = p;
			if (span > mx) mx = span;
		}
		if (np < 2 || mx < 1) return;
		int changed = 0;
		for (int i = 0; i < np; i++) {
			int p = ps[i];
			int bars = m_node[p].bars;
			int rep = m_node[p].repeat;
			if (bars < 1) bars = 1;
			if (rep < 1) rep = 1;
			if (bars * rep >= mx) continue;
			if (mx <= 64) {
				m_node[p].bars = mx;
				m_node[p].repeat = 1;
			} else {
				int r = (mx + 63) / 64;
				if (r < 1) r = 1;
				if (r > 8) r = 8;
				int b = (mx + r - 1) / r;
				if (b > 64) b = 64;
				if (b < 1) b = 1;
				m_node[p].bars = b;
				m_node[p].repeat = r;
			}
			changed = 1;
		}
		if (changed) NotifySelChanged();
	}
	int ExportGraph(ScSecNodeOpt* nodes, int maxN, ScSecLink* links, int maxL, int* nLink, uint8_t* reach) const {
		int n = m_nNode;
		if (n > maxN) n = maxN;
		if (n < 0) n = 0;
		for (int i = 0; i < n; i++) {
			const SgNode& nd = m_node[i];
			nodes[i].kind = (uint8_t)nd.kind;
			if (nd.kind == SC_SEC_LOOP) {
				nodes[i].bars = 0;
				nodes[i].repeat = 1;
				nodes[i].arrange = 0;
				nodes[i].drumArrange = 0;
				nodes[i].form = 0;
				nodes[i].melFlow = 0;
			} else {
				nodes[i].bars = (uint8_t)((nd.bars >= 1 && nd.bars <= 64) ? nd.bars : 16);
				nodes[i].repeat = (uint8_t)((nd.repeat >= 1 && nd.repeat <= 8) ? nd.repeat : 1);
				nodes[i].arrange = (uint8_t)(nd.arrange & 15);
				nodes[i].drumArrange = (uint8_t)(nd.drumArr & 15);
				nodes[i].form = (uint8_t)((nd.form >= 0 && nd.form <= 100) ? nd.form : 0);
				nodes[i].melFlow = (uint8_t)((nd.melFlow >= 0 && nd.melFlow < SC_MF_COUNT) ? nd.melFlow : 0);
			}
		}
		int ln = 0;
		if (links && maxL > 0) {
			for (int e = 0; e < m_nEdge && ln < maxL; e++) {
				if (m_edge[e].a < 0 || m_edge[e].b < 0 || m_edge[e].a >= n || m_edge[e].b >= n) continue;
				links[ln].a = (uint8_t)m_edge[e].a;
				links[ln].b = (uint8_t)m_edge[e].b;
				ln++;
			}
		}
		if (nLink) *nLink = ln;
		if (reach) CollectReach(reach);
		return n;
	}
	/* 下部の構成表示。同時に鳴る枝は [A+B] と書く。onPath は届くカード。 */
	void DescribeOrder(CString& out, uint8_t* onPath) const {
		uint8_t reach[MAXN];
		for (int i = 0; i < MAXN; i++) reach[i] = 0;
		int start = CollectReach(reach);
		if (onPath) for (int i = 0; i < MAXN; i++) onPath[i] = reach[i] ? true : false;
		if (start < 0) {
			out = LL14(L"構成順: （左パレットからカードを配置してください）", L"Order: (drop cards from the left palette)", L"Ordre: (glissez des cartes)", L"Ordine: (trascina le carte)", L"Orden: (arrastra tarjetas)", L"순서: (왼쪽에서 카드를 배치)", L"顺序: （请从左侧放置卡片）", L"الترتيب: (اسحب البطاقات)", L"Порядок: (добавьте карточки)", L"Folge: (Karten platzieren)", L"Ordem: (arraste cartões)", L"Volgorde: (plaats kaarten)", L"Kolejność: (dodaj karty)", L"Sıra: (kart yerleştir)");
			return;
		}
		int indegR[MAXN];
		for (int i = 0; i < MAXN; i++) indegR[i] = 0;
		for (int e = 0; e < m_nEdge; e++) {
			int a = m_edge[e].a, b = m_edge[e].b;
			if (a >= 0 && a < m_nNode && b >= 0 && b < m_nNode && reach[a] && reach[b]) indegR[b]++;
		}
		int topo[MAXN], nt = 0, dq[MAXN], ds = 0, de = 0;
		for (int i = 0; i < m_nNode; i++)
			if (reach[i] && indegR[i] == 0) dq[de++] = i;
		while (ds < de && nt < MAXN) {
			int c = dq[ds++];
			topo[nt++] = c;
			for (int e = 0; e < m_nEdge; e++) {
				if (m_edge[e].a != c) continue;
				int b = m_edge[e].b;
				if (b < 0 || b >= m_nNode || !reach[b]) continue;
				if (--indegR[b] == 0) dq[de++] = b;
			}
		}
		int sb[MAXN], eb[MAXN];
		for (int i = 0; i < MAXN; i++) sb[i] = eb[i] = -1;
		for (int ti = 0; ti < nt; ti++) {
			int n = topo[ti];
			int st = 0, np = 0, parEnd = 0;
			for (int e = 0; e < m_nEdge; e++) {
				if (m_edge[e].b != n) continue;
				int a = m_edge[e].a;
				if (a < 0 || a >= m_nNode || !reach[a] || sb[a] < 0) continue;
				np++;
				if (eb[a] > parEnd) parEnd = eb[a];
			}
			if (np > 0) st = parEnd;
			sb[n] = st;
			int bars = (m_node[n].kind == SC_SEC_LOOP || m_node[n].kind == SC_SEC_NONE) ? 0
				: (((m_node[n].bars >= 1 && m_node[n].bars <= 64) ? m_node[n].bars : 16)
					* ((m_node[n].repeat >= 1 && m_node[n].repeat <= 8) ? m_node[n].repeat : 1));
			eb[n] = st + bars;
		}
		int total = 0;
		for (int i = 0; i < m_nNode; i++) if (eb[i] > total) total = eb[i];
		out = LL14(L"構成: ", L"Form: ", L"Forme: ", L"Forma: ", L"Forma: ", L"구성: ", L"构成: ", L"التكوين: ", L"Форма: ", L"Form: ", L"Forma: ", L"Vorm: ", L"Układ: ", L"Biçim: ");
		if (total <= 0) {
			out += LL14(L"（小節なし）", L"(no bars)", L"(aucune)", L"(nessuna)", L"(ninguna)", L"(없음)", L"（无小节）", L"(لا مقاييس)", L"(нет)", L"(keine)", L"(nenhum)", L"(geen)", L"(brak)", L"(yok)");
			return;
		}
		int prevN = -1;
		int prevId[MAXN], nPrev = 0, run = 0;
		auto flush = [&]() {
			if (run <= 0 || nPrev <= 0) return;
			if (prevN >= 0) out += L" → ";
			if (nPrev > 1) out += L"[";
			for (int k = 0; k < nPrev; k++) {
				if (k > 0) out += L"+";
				out += KindName(m_node[prevId[k]].kind);
			}
			if (nPrev > 1) out += L"]";
			wchar_t num[16];
			swprintf_s(num, L"(%d)", run);
			out += num;
			prevN++;
		};
		for (int g = 0; g < total; g++) {
			int cur[MAXN], nc = 0;
			for (int i = 0; i < m_nNode && nc < MAXN; i++)
				if (sb[i] >= 0 && g >= sb[i] && g < eb[i]) cur[nc++] = i;
			int same = (nc == nPrev);
			if (same) {
				for (int k = 0; k < nc; k++) if (cur[k] != prevId[k]) same = 0;
			}
			if (!same) {
				flush();
				nPrev = nc;
				for (int k = 0; k < nc; k++) prevId[k] = cur[k];
				run = (nc > 0) ? 1 : 0;
			} else run++;
		}
		flush();
		wchar_t tail[48];
		const wchar_t* tailFmt = LL14(L"  [計%d小節]", L"  [%d bars]", L"  [%d mes.]", L"  [%d batt.]", L"  [%d comp.]", L"  [총 %d마디]", L"  [共%d小节]", L"  [%d]", L"  [%d т.]", L"  [%d Takte]", L"  [%d comp.]", L"  [%d maten]", L"  [%d takt.]", L"  [%d ölçü]");
		swprintf_s(tail, tailFmt, total);
		out += tail;
	}

protected:
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
	afx_msg void OnLButtonDown(UINT, CPoint);
	afx_msg void OnLButtonUp(UINT, CPoint);
	afx_msg void OnMouseMove(UINT, CPoint);
	afx_msg void OnLButtonDblClk(UINT, CPoint);
	afx_msg void OnRButtonDown(UINT, CPoint);
	DECLARE_MESSAGE_MAP()

private:
	SgNode m_node[MAXN]; int m_nNode;
	SgEdge m_edge[MAXE]; int m_nEdge;
	int m_mode;      /* 0=無 1=移動 2=接続 */
	int m_active;    /* ドラッグ操作中ノード */
	int m_selected;  /* インスペクタ選択中ノード */
	int m_hoverNode; /* 接続ドラッグ中のホバー先 */
	int m_dx, m_dy;
	CPoint m_mouse;
	int m_melVol;
	int m_melPitch;
	CFont* m_font;
	CFont m_fontUi;
	CFont m_fontBold;
	CFont m_fontSmall;

	void EnsureFonts() {
		if (!m_fontUi.GetSafeHandle()) {
			m_fontUi.CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0,
				DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
				CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Yu Gothic UI");
		}
		if (!m_fontBold.GetSafeHandle()) {
			m_fontBold.CreateFontW(-13, 0, 0, 0, FW_BOLD, FALSE, FALSE, 0,
				DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
				CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Yu Gothic UI");
		}
		if (!m_fontSmall.GetSafeHandle()) {
			m_fontSmall.CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0,
				DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
				CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Yu Gothic UI");
		}
	}

	static COLORREF KindColor(int k) {
		switch (k) {
		case SC_SEC_INTRO: return RGB(48, 144, 92);
		case SC_SEC_BODY:  return RGB(52, 108, 196);
		case SC_SEC_INTER: return RGB(196, 128, 38);
		case SC_SEC_END:   return RGB(162, 70, 148);
		case SC_SEC_LOOP:  return RGB(34, 152, 168);
		default:           return RGB(110, 110, 120);
		}
	}

	static void FillNodeDefaults(SgNode& nd, int kind) {
		nd.kind = kind;
		nd.repeat = 1;
		nd.melFlow = SC_MF_STYLE;
		switch (kind) {
		case SC_SEC_INTRO: nd.bars = 8;  nd.arrange = 0; nd.drumArr = 2;  nd.form = 0;  break; /* Arr A / D.Arr C リムで導入 */
		case SC_SEC_BODY:  nd.bars = 16; nd.arrange = 0; nd.drumArr = 0;  nd.form = 0;  break; /* Arr A / D.Arr A 基本キット */
		case SC_SEC_INTER: nd.bars = 8;  nd.arrange = 7; nd.drumArr = 8;  nd.form = 0;  break; /* Arr H / D.Arr I ライド */
		case SC_SEC_END:   nd.bars = 4;  nd.arrange = 3; nd.drumArr = 10; nd.form = 0;  break; /* Arr D / D.Arr K キメ */
		case SC_SEC_LOOP:  nd.bars = 0;  nd.arrange = 0; nd.drumArr = 0;  nd.form = 0;  break;
		default:           nd.bars = 16; nd.arrange = 0; nd.drumArr = 0;  nd.form = 0;  break;
		}
	}

	void SeedDefault() {
		/* 既定 = ループ → イントロ(8) → 本体(16,A) → 間奏(8,H) → 本体(16,D) → エンディング(4,D)
		   ループは頭へ戻す印なので先頭に置く。ここから何本に分けてもよい。 */
		struct DefItem { int kind, bars, arr, darr, form; };
		static const DefItem seq[] = {
			{ SC_SEC_LOOP,  0,  0, 0,  0 },
			{ SC_SEC_INTRO, 8,  0, 2,  0 },
			{ SC_SEC_BODY,  16, 0, 0,  0 },
			{ SC_SEC_INTER, 8,  7, 8,  0 },
			{ SC_SEC_BODY,  16, 3, 5,  0 },
			{ SC_SEC_END,   4,  3, 10, 0 }
		};
		m_nNode = 0; m_nEdge = 0;
		for (int i = 0; i < (int)(sizeof(seq) / sizeof(seq[0])); i++) {
			SgNode& nd = m_node[m_nNode];
			FillNodeDefaults(nd, seq[i].kind);
			nd.bars = seq[i].bars;
			nd.arrange = seq[i].arr;
			nd.drumArr = seq[i].darr;
			nd.form = seq[i].form;
			nd.x = WORK_X + 14 + (i % 3) * (CARD_W + 42);
			nd.y = TOP_H + 22 + (i / 3) * (CARD_H + 34);
			if (i > 0) { m_edge[m_nEdge].a = i - 1; m_edge[m_nEdge].b = i; m_nEdge++; }
			m_nNode++;
		}
		m_selected = 2; /* 最初の本体 */
	}

	CRect BtnRect(int idx, int cw) const {
		int y0 = 3, y1 = TOP_H - 3;
		if (idx == 0) return CRect(6, y0, 162, y1);
		if (idx == 1) return CRect(168, y0, 340, y1);
		int rx = cw - 6;
		if (idx == 3) return CRect(rx - 62, y0, rx, y1);
		return CRect(rx - 62 - 6 - 58, y0, rx - 62 - 6, y1);
	}
	int NodeWidth(int i) const { return (m_node[i].kind == SC_SEC_LOOP) ? (int)LOOP_W : (int)CARD_W; }
	CRect NodeRect(int i) const { return CRect(m_node[i].x, m_node[i].y, m_node[i].x + NodeWidth(i), m_node[i].y + CARD_H); }
	CPoint OutPort(int i) const { return CPoint(m_node[i].x + NodeWidth(i), m_node[i].y + CARD_H / 2); }
	CPoint InPort(int i)  const { return CPoint(m_node[i].x, m_node[i].y + CARD_H / 2); }
	CRect PaletteRect(int k) const {
		return CRect(PAL_X, TOP_H + 8 + k * (PAL_H + 8), PAL_X + PAL_W, TOP_H + 8 + k * (PAL_H + 8) + PAL_H);
	}
	int HitPalette(CPoint p) const {
		for (int k = 0; k < 5; k++) if (PaletteRect(k).PtInRect(p)) return k + 1;
		return 0;
	}
	int HitNode(CPoint p) const {
		for (int i = m_nNode - 1; i >= 0; i--) if (NodeRect(i).PtInRect(p)) return i;
		return -1;
	}
	int HitPort(CPoint p) const {
		for (int i = m_nNode - 1; i >= 0; i--) {
			CPoint o = OutPort(i);
			if ((p.x - o.x) * (p.x - o.x) + (p.y - o.y) * (p.y - o.y) <= (PORT_R + 4) * (PORT_R + 4)) return i;
		}
		return -1;
	}
	int HitEdge(CPoint p) const {
		for (int e = 0; e < m_nEdge; e++) {
			CPoint a = OutPort(m_edge[e].a), b = InPort(m_edge[e].b);
			int span = abs(b.x - a.x) / 2; if (span < 36) span = 36;
			CPoint c1(a.x + span, a.y), c2(b.x - span, b.y);
			for (int s = 0; s <= 16; s++) {
				double t = (double)s / 16.0, u = 1.0 - t;
				double px = u*u*u*a.x + 3*u*u*t*c1.x + 3*u*t*t*c2.x + t*t*t*b.x;
				double py = u*u*u*a.y + 3*u*u*t*c1.y + 3*u*t*t*c2.y + t*t*t*b.y;
				double d2 = (p.x - px)*(p.x - px) + (p.y - py)*(p.y - py);
				if (d2 <= 64.0) return e;
			}
		}
		return -1;
	}
	int AddNode(int kind, int x, int y) {
		if (m_nNode >= MAXN) return -1;
		SgNode& nd = m_node[m_nNode];
		FillNodeDefaults(nd, kind);
		nd.x = x; nd.y = y;
		m_selected = m_nNode;
		return m_nNode++;
	}
	void RemoveNode(int idx) {
		if (idx < 0 || idx >= m_nNode) return;
		int w = 0;
		for (int e = 0; e < m_nEdge; e++) {
			if (m_edge[e].a == idx || m_edge[e].b == idx) continue;
			SgEdge ed = m_edge[e];
			if (ed.a > idx) ed.a--; if (ed.b > idx) ed.b--;
			m_edge[w++] = ed;
		}
		m_nEdge = w;
		for (int i = idx; i + 1 < m_nNode; i++) m_node[i] = m_node[i + 1];
		m_nNode--;
		if (m_selected == idx) m_selected = (m_nNode > 0) ? (idx < m_nNode ? idx : m_nNode - 1) : -1;
		else if (m_selected > idx) m_selected--;
	}
	void AddEdge(int a, int b) {
		if (a < 0 || b < 0 || a == b || m_nEdge >= MAXE) return;
		if (BadConnect(a, b)) return;
		for (int e = 0; e < m_nEdge; e++) if (m_edge[e].a == a && m_edge[e].b == b) return;
		m_edge[m_nEdge].a = a; m_edge[m_nEdge].b = b; m_nEdge++;
		AlignJoinBars(b);
	}
	void DrawCard(CDC& dc, const CRect& r, const SgNode* nd, int palKind, bool selected, bool hover, bool palette, bool isStart, bool onPath);
	void DrawArrow(CDC& dc, CPoint a, CPoint b, COLORREF col);
	void DrawToolBtn(CDC& dc, const CRect& r, const wchar_t* text, bool on, COLORREF onCol);
};

BEGIN_MESSAGE_MAP(CSecGraphCanvas, CWnd)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_LBUTTONDBLCLK()
	ON_WM_RBUTTONDOWN()
END_MESSAGE_MAP()

void CSecGraphCanvas::DrawToolBtn(CDC& dc, const CRect& r, const wchar_t* text, bool on, COLORREF onCol)
{
	COLORREF bg = on ? onCol : RGB(44, 48, 60);
	COLORREF bd = on ? RGB(230, 235, 245) : RGB(80, 86, 104);
	CBrush fill(bg);
	CPen pen(PS_SOLID, 1, bd);
	CBrush* ob = dc.SelectObject(&fill);
	CPen* op = dc.SelectObject(&pen);
	dc.RoundRect(r.left, r.top, r.right, r.bottom, 6, 6);
	dc.SelectObject(ob);
	dc.SelectObject(op);
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(on ? RGB(255, 255, 255) : RGB(195, 202, 218));
	CRect tr = r;
	dc.DrawText(text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void CSecGraphCanvas::DrawCard(CDC& dc, const CRect& r, const SgNode* nd, int palKind, bool selected, bool hover, bool palette, bool isStart, bool onPath)
{
	const int kind = nd ? nd->kind : palKind;
	COLORREF base = KindColor(kind);
	if (!palette && !onPath) {
		base = RGB((GetRValue(base) + 45) / 2, (GetGValue(base) + 45) / 2, (GetBValue(base) + 52) / 2);
	}
	CBrush fill(base);
	COLORREF bd = selected ? RGB(255, 224, 96) : (hover ? RGB(140, 230, 255) : (isStart ? RGB(255, 255, 255) : RGB(28, 30, 38)));
	CPen pen(PS_SOLID, (selected || hover) ? 3 : (isStart ? 2 : 1), bd);
	CBrush* ob = dc.SelectObject(&fill);
	CPen* op = dc.SelectObject(&pen);
	dc.RoundRect(r.left, r.top, r.right, r.bottom, 8, 8);
	dc.SelectObject(ob);
	dc.SelectObject(op);
	dc.SetBkMode(TRANSPARENT);

	if (palette || !nd) {
		CFont* of1 = m_fontBold.GetSafeHandle() ? dc.SelectObject(&m_fontBold) : NULL;
		dc.SetTextColor(RGB(255, 255, 255));
		CRect tr = r;
		dc.DrawText(KindName(kind), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (of1) dc.SelectObject(of1);
	} else if (nd->kind == SC_SEC_LOOP) {
		/* 「| ループ区切り」スリムカード：音楽の複縦線＋LOOP表記でひと目で位相リセットと分かる */
		CRect bar1(r.left + 8, r.top + 6, r.left + 11, r.bottom - 6);
		CRect bar2(r.left + 13, r.top + 6, r.left + 15, r.bottom - 6);
		dc.FillSolidRect(&bar1, RGB(255, 245, 190));
		dc.FillSolidRect(&bar2, RGB(255, 245, 190));
		CRect r1(r.left + 16, r.top + 4, r.right - 6, r.top + 23);
		CRect r2(r.left + 16, r.top + 23, r.right - 6, r.bottom - 3);
		CFont* of1 = m_fontBold.GetSafeHandle() ? dc.SelectObject(&m_fontBold) : NULL;
		dc.SetTextColor(RGB(255, 255, 255));
		dc.DrawText(L"LOOP", -1, &r1, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (of1) dc.SelectObject(of1);
		CFont* of2 = m_fontSmall.GetSafeHandle() ? dc.SelectObject(&m_fontSmall) : NULL;
		dc.SetTextColor(RGB(220, 250, 255));
		dc.DrawText(L"頭戻し", -1, &r2, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (of2) dc.SelectObject(of2);
	} else {
		/* 3段。セクション名 / Arr と D.Arr / 小節と BGM。詰めずにそのまま置く。 */
		wchar_t line1[64], line2[64], line3[64];
		wchar_t arrCh = (wchar_t)(L'A' + (nd->arrange & 15));
		wchar_t dch = (wchar_t)(L'A' + (nd->drumArr & 15));
		swprintf_s(line1, L"%s", KindName(kind));
		swprintf_s(line2, L"Arr:%c    D.Arr:%c", arrCh, dch);
		if (nd->repeat > 1)
			swprintf_s(line3, L"%d小節×%d    BGM:%d", nd->bars, nd->repeat, nd->form);
		else
			swprintf_s(line3, L"%d小節    BGM:%d", nd->bars, nd->form);
		CRect r1(r.left + 8, r.top + 3, r.right - 10, r.top + 26);
		CRect r2(r.left + 8, r.top + 26, r.right - 10, r.top + 48);
		CRect r3(r.left + 8, r.top + 48, r.right - 10, r.bottom - 4);
		CFont* of1 = m_fontBold.GetSafeHandle() ? dc.SelectObject(&m_fontBold) : NULL;
		dc.SetTextColor(RGB(255, 255, 255));
		dc.DrawText(line1, -1, &r1, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (of1) dc.SelectObject(of1);
		CFont* of2 = m_fontUi.GetSafeHandle() ? dc.SelectObject(&m_fontUi) : NULL;
		dc.SetTextColor(RGB(255, 236, 170));
		dc.DrawText(line2, -1, &r2, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (of2) dc.SelectObject(of2);
		CFont* of3 = m_fontSmall.GetSafeHandle() ? dc.SelectObject(&m_fontSmall) : NULL;
		dc.SetTextColor(RGB(235, 240, 250));
		dc.DrawText(line3, -1, &r3, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (of3) dc.SelectObject(of3);
	}

	if (isStart) {
		CRect br(r.left + 2, r.top - 14, r.left + 48, r.top);
		CBrush sb(RGB(245, 200, 60));
		CPen sp(PS_SOLID, 1, RGB(60, 45, 10));
		CBrush* obs = dc.SelectObject(&sb);
		CPen* ops = dc.SelectObject(&sp);
		CFont* ofb = m_fontSmall.GetSafeHandle() ? dc.SelectObject(&m_fontSmall) : NULL;
		dc.RoundRect(br.left, br.top, br.right, br.bottom, 4, 4);
		dc.SetTextColor(RGB(25, 22, 12));
		dc.DrawText(L"START", -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (ofb) dc.SelectObject(ofb);
		dc.SelectObject(obs);
		dc.SelectObject(ops);
	}
	if (!palette) {
		CPoint o(r.right, (r.top + r.bottom) / 2), in(r.left, (r.top + r.bottom) / 2);
		CBrush pb(RGB(250, 250, 255));
		CPen pp(PS_SOLID, 1, RGB(40, 44, 56));
		CBrush* ob2 = dc.SelectObject(&pb);
		CPen* op2 = dc.SelectObject(&pp);
		dc.Ellipse(o.x - PORT_R, o.y - PORT_R, o.x + PORT_R, o.y + PORT_R);
		CBrush ib(RGB(175, 182, 198));
		dc.SelectObject(&ib);
		dc.Ellipse(in.x - 4, in.y - 4, in.x + 4, in.y + 4);
		dc.SelectObject(ob2);
		dc.SelectObject(op2);
	}
}

void CSecGraphCanvas::DrawArrow(CDC& dc, CPoint a, CPoint b, COLORREF col)
{
	int span = abs(b.x - a.x) / 2;
	if (span < 36) span = 36;
	CPoint pts[4] = { a, CPoint(a.x + span, a.y), CPoint(b.x - span, b.y), b };
	CPen pen(PS_SOLID, 2, col);
	CPen* op = dc.SelectObject(&pen);
	dc.PolyBezier(pts, 4);
	double ang = atan2((double)(b.y - pts[2].y), (double)(b.x - pts[2].x));
	const double h = 10.0, w = 0.45;
	CPoint tri[3] = {
		b,
		CPoint(b.x - (int)(h * cos(ang - w)), b.y - (int)(h * sin(ang - w))),
		CPoint(b.x - (int)(h * cos(ang + w)), b.y - (int)(h * sin(ang + w)))
	};
	CBrush ab(col);
	CBrush* ob = dc.SelectObject(&ab);
	dc.Polygon(tri, 3);
	dc.SelectObject(ob);
	dc.SelectObject(op);
}

void CSecGraphCanvas::OnPaint()
{
	CPaintDC pdc(this);
	CRect rc; GetClientRect(&rc);
	if (rc.Width() <= 0 || rc.Height() <= 0) return;
	CDC mem; mem.CreateCompatibleDC(&pdc);
	CBitmap bmp; bmp.CreateCompatibleBitmap(&pdc, rc.Width(), rc.Height());
	CBitmap* ob = mem.SelectObject(&bmp);
	EnsureFonts();
	CFont* useF = m_fontUi.GetSafeHandle() ? &m_fontUi : m_font;
	CFont* of = useF ? mem.SelectObject(useF) : NULL;

	/* 背景＋ドットグリッド */
	mem.FillSolidRect(&rc, RGB(26, 28, 36));
	for (int gy = TOP_H + 16; gy < rc.bottom - BOT_H; gy += 18) {
		for (int gx = WORK_X + 12; gx < rc.right - 6; gx += 18) {
			mem.SetPixelV(gx, gy, RGB(46, 50, 64));
		}
	}

	/* 上部ツールバー */
	CRect topBar(0, 0, rc.Width(), TOP_H);
	mem.FillSolidRect(&topBar, RGB(20, 22, 29));
	DrawToolBtn(mem, BtnRect(0, rc.Width()),
		m_melVol ? LL14(L"メロディ音量: ON", L"Mel Vol: ON", L"Vol Mél: ON", L"Vol Mel: ON", L"Vol Mel: ON", L"멜로디음량: ON", L"旋律音量: ON", L"شدة اللحن: ON", L"Громк.мел: ON", L"Mel-Vol: EIN", L"Vol Mel: ON", L"Mel Vol: AAN", L"Głośn.mel: ON", L"Mel Ses: AÇIK")
		         : LL14(L"メロディ音量: OFF", L"Mel Vol: OFF", L"Vol Mél: OFF", L"Vol Mel: OFF", L"Vol Mel: OFF", L"멜로디음량: OFF", L"旋律音量: OFF", L"شدة اللحن: OFF", L"Громк.мел: OFF", L"Mel-Vol: AUS", L"Vol Mel: OFF", L"Mel Vol: UIT", L"Głośn.mel: OFF", L"Mel Ses: KAPALI"),
		m_melVol != 0, RGB(50, 140, 88));
	DrawToolBtn(mem, BtnRect(1, rc.Width()),
		m_melPitch ? LL14(L"メロディピッチ: ON", L"Mel Pitch: ON", L"Haut.Mél: ON", L"Inton.Mel: ON", L"Alt.Mel: ON", L"멜로디피치: ON", L"旋律音高: ON", L"طبقة اللحن: ON", L"Выс.мел: ON", L"Mel-Pitch: EIN", L"Alt Mel: ON", L"Mel Pitch: AAN", L"Wys.mel: ON", L"Mel Perde: AÇIK")
		           : LL14(L"メロディピッチ: OFF", L"Mel Pitch: OFF", L"Haut.Mél: OFF", L"Inton.Mel: OFF", L"Alt.Mel: OFF", L"멜로디피치: OFF", L"旋律音高: OFF", L"طبقة اللحن: OFF", L"Выс.мел: OFF", L"Mel-Pitch: AUS", L"Alt Mel: OFF", L"Mel Pitch: UIT", L"Wys.mel: OFF", L"Mel Perde: KAPALI"),
		m_melPitch != 0, RGB(58, 114, 196));
	DrawToolBtn(mem, BtnRect(2, rc.Width()),
		LL14(L"既定", L"Default", L"Défaut", L"Predef.", L"Defecto", L"기본", L"默认", L"افتراضي", L"Сброс", L"Standard", L"Padrão", L"Standaard", L"Domyśl.", L"Vars."),
		false, RGB(80, 90, 110));
	DrawToolBtn(mem, BtnRect(3, rc.Width()),
		LL14(L"クリア", L"Clear", L"Effacer", L"Pulisci", L"Limpiar", L"지우기", L"清空", L"مسح", L"Очистить", L"Leeren", L"Limpar", L"Wissen", L"Wyczyść", L"Temizle"),
		false, RGB(140, 64, 64));

	/* 左パレット背景 */
	CRect pal(0, TOP_H, WORK_X - 4, rc.bottom - BOT_H);
	mem.FillSolidRect(&pal, RGB(21, 23, 30));
	for (int k = 0; k < 5; k++) DrawCard(mem, PaletteRect(k), NULL, k + 1, false, false, true, false, true);

	/* 境界線 */
	CPen gl(PS_SOLID, 1, RGB(54, 58, 74));
	CPen* og = mem.SelectObject(&gl);
	mem.MoveTo(0, TOP_H); mem.LineTo(rc.Width(), TOP_H);
	mem.MoveTo(WORK_X - 4, TOP_H); mem.LineTo(WORK_X - 4, rc.bottom - BOT_H);
	mem.MoveTo(0, rc.bottom - BOT_H); mem.LineTo(rc.Width(), rc.bottom - BOT_H);
	mem.SelectObject(og);

	/* 開始から届くカード。複数の出口はミックス、循環の先は経路に入れない。 */
	uint8_t reach[MAXN];
	bool onPath[MAXN];
	CString prevTxt;
	DescribeOrder(prevTxt, reach);
	for (int i = 0; i < MAXN; i++) onPath[i] = reach[i] ? true : false;
	int indeg[MAXN];
	for (int i = 0; i < MAXN; i++) indeg[i] = 0;
	for (int e = 0; e < m_nEdge; e++)
		if (m_edge[e].b >= 0 && m_edge[e].b < MAXN) indeg[m_edge[e].b]++;
	int outd[MAXN];
	for (int i = 0; i < MAXN; i++) outd[i] = 0;
	for (int e = 0; e < m_nEdge; e++)
		if (m_edge[e].a >= 0 && m_edge[e].a < MAXN) outd[m_edge[e].a]++;

	/* 矢印。複数本は琥珀色。経路外は暗い。戻そうとする線は赤。 */
	for (int e = 0; e < m_nEdge; e++) {
		int a = m_edge[e].a, b = m_edge[e].b;
		bool live = (a >= 0 && a < MAXN && b >= 0 && b < MAXN && reach[a] && reach[b]);
		COLORREF col = !live ? RGB(84, 90, 104) : (outd[a] > 1 ? RGB(255, 176, 84) : RGB(205, 212, 228));
		DrawArrow(mem, OutPort(a), InPort(b), col);
	}
	if (m_mode == 2 && m_active >= 0) {
		COLORREF dragCol = (m_hoverNode == -2) ? RGB(220, 72, 72) : RGB(255, 230, 120);
		DrawArrow(mem, OutPort(m_active), m_mouse, dragCol);
	}

	/* カード */
	for (int i = 0; i < m_nNode; i++) {
		bool sel = (i == m_selected);
		bool hov = (m_mode == 2 && m_hoverNode == i);
		int isRoot = (onPath[i] && indeg[i] == 0);
		DrawCard(mem, NodeRect(i), &m_node[i], 0, sel, hov, false, isRoot ? true : false, onPath[i]);
	}

	/* 下部プレビューバー */
	CRect botBar(0, rc.bottom - BOT_H + 1, rc.Width(), rc.bottom);
	mem.FillSolidRect(&botBar, RGB(18, 20, 26));
	mem.SetBkMode(TRANSPARENT);
	mem.SetTextColor(RGB(215, 224, 240));
	CRect btr = botBar; btr.left += 8; btr.right -= 8;
	mem.DrawText(prevTxt, &btr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

	if (of) mem.SelectObject(of);
	pdc.BitBlt(0, 0, rc.Width(), rc.Height(), &mem, 0, 0, SRCCOPY);
	mem.SelectObject(ob);
}

void CSecGraphCanvas::OnLButtonDown(UINT, CPoint p)
{
	SetFocus();
	CRect rc; GetClientRect(&rc);
	if (p.y < TOP_H) {
		if (BtnRect(0, rc.Width()).PtInRect(p)) { m_melVol = !m_melVol; Invalidate(FALSE); return; }
		if (BtnRect(1, rc.Width()).PtInRect(p)) { m_melPitch = !m_melPitch; Invalidate(FALSE); return; }
		if (BtnRect(2, rc.Width()).PtInRect(p)) { SeedDefault(); Invalidate(FALSE); NotifySelChanged(); return; }
		if (BtnRect(3, rc.Width()).PtInRect(p)) { m_nNode = 0; m_nEdge = 0; m_selected = -1; Invalidate(FALSE); NotifySelChanged(); return; }
		return;
	}
	if (p.y >= rc.bottom - BOT_H) return;
	int pal = HitPalette(p);
	if (pal) {
		int idx = AddNode(pal, WORK_X + 12, TOP_H + 20);
		if (idx >= 0) {
			m_mode = 1; m_active = idx; m_selected = idx; m_dx = NodeWidth(idx) / 2; m_dy = CARD_H / 2;
			m_node[idx].x = max((int)WORK_X, p.x - m_dx);
			m_node[idx].y = max((int)TOP_H + 18, p.y - m_dy);
			SetCapture(); Invalidate(FALSE); NotifySelChanged();
		}
		return;
	}
	int port = HitPort(p);
	if (port >= 0) {
		m_mode = 2; m_active = port; m_selected = port; m_hoverNode = -1; m_mouse = p;
		SetCapture(); Invalidate(FALSE); NotifySelChanged();
		return;
	}
	int node = HitNode(p);
	if (node >= 0) {
		m_mode = 1; m_active = node; m_selected = node;
		m_dx = p.x - m_node[node].x; m_dy = p.y - m_node[node].y;
		SetCapture(); Invalidate(FALSE); NotifySelChanged();
		return;
	}
	m_mode = 0; m_active = -1;
}

void CSecGraphCanvas::OnMouseMove(UINT, CPoint p)
{
	if (m_mode == 1 && m_active >= 0) {
		CRect rc; GetClientRect(&rc);
		int nw = NodeWidth(m_active);
		int nx = p.x - m_dx, ny = p.y - m_dy;
		if (nx < WORK_X) nx = WORK_X;
		if (ny < TOP_H + 18) ny = TOP_H + 18;
		if (nx + nw > rc.right - 8) nx = rc.right - 8 - nw;
		if (ny + CARD_H > rc.bottom - BOT_H - 4) ny = rc.bottom - BOT_H - 4 - CARD_H;
		m_node[m_active].x = nx; m_node[m_active].y = ny;
		Invalidate(FALSE);
	} else if (m_mode == 2) {
		m_mouse = p;
		int h = HitNode(p);
		if (h == m_active) h = -1;
		else if (h >= 0 && BadConnect(m_active, h)) h = -2;
		m_hoverNode = h;
		Invalidate(FALSE);
	}
}

void CSecGraphCanvas::OnLButtonUp(UINT, CPoint p)
{
	if (GetCapture() == this) ReleaseCapture();
	if (m_mode == 2 && m_active >= 0) {
		int tgt = HitNode(p);
		if (tgt >= 0 && tgt != m_active) AddEdge(m_active, tgt);
	}
	m_mode = 0; m_active = -1; m_hoverNode = -1;
	Invalidate(FALSE);
}

void CSecGraphCanvas::OnLButtonDblClk(UINT, CPoint p)
{
	CRect rc; GetClientRect(&rc);
	if (p.x >= WORK_X && p.y > TOP_H && p.y < rc.bottom - BOT_H && HitNode(p) < 0 && HitPalette(p) == 0) {
		int nx = max((int)WORK_X, p.x - CARD_W / 2);
		int ny = max((int)TOP_H + 18, p.y - CARD_H / 2);
		AddNode(SC_SEC_BODY, nx, ny);
		Invalidate(FALSE);
		NotifySelChanged();
	}
}

void CSecGraphCanvas::OnRButtonDown(UINT, CPoint p)
{
	int node = HitNode(p);
	if (node >= 0) { RemoveNode(node); Invalidate(FALSE); NotifySelChanged(); return; }
	int e = HitEdge(p);
	if (e >= 0) { for (int k = e; k + 1 < m_nEdge; k++) m_edge[k] = m_edge[k + 1]; m_nEdge--; Invalidate(FALSE); }
}

class CSasamiAutoArrangeDlg : public CCustomBlurDialogExBase
{
	DECLARE_DYNAMIC(CSasamiAutoArrangeDlg)
public:
	CSasamiAutoArrangeDlg(const ScAutoArrangeHost* host, CWnd* parent);
	virtual ~CSasamiAutoArrangeDlg();

protected:
	virtual BOOL OnInitDialog();
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	virtual void OnOK();
	virtual void OnCancel();
	afx_msg void OnPreview();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnClose();
	afx_msg void OnSize(UINT nType, int cx, int cy);
	void FitToWorkArea();
	afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg LRESULT OnNodeSelected(WPARAM wp, LPARAM lp);
	afx_msg void OnStyleChanged();
	afx_msg void OnNodePropChanged();
	afx_msg void OnTgtChClicked(UINT nID);
	afx_msg void OnDrmChClicked(UINT nID);
	afx_msg void OnGraphPick();
	afx_msg void OnGraphSave();
	afx_msg void OnGraphLoad();
	afx_msg void OnGraphRename();
	afx_msg void OnGraphDelete();
	DECLARE_MESSAGE_MAP()

	void LayoutChrome();
	void ReadOpt(ScAutoArrangeOpt* o);
	void Restore();
	int ApplyNow(ScAutoArrangeResult* r);
	void ShowResult(const ScAutoArrangeResult& r);
	void SetHeard(int on);
	void StopHeard();
	void SyncChExclusivity();
	void RefillNodeArrange();
	void SyncInspectorFromNode();
	void SyncNodeFromInspector();
	void UpdateNodeFormCaption();
	int NumCh() const;
	void Say(const wchar_t* s);
	void SetupTips();
	int ReadGraphBook(SaaGraphFile* book);
	int WriteGraphBook(const SaaGraphFile* book);
	int FindGraphName(const SaaGraphFile* book, const wchar_t* name) const;
	void NormGraphName(wchar_t* dst, int cap, const wchar_t* src) const;
	void CurrentGraphName(wchar_t* dst, int cap);
	void DefaultGraphName(const SaaGraphFile* book, wchar_t* dst);
	void RefillGraphCombo(const wchar_t* selectName);

	const ScAutoArrangeHost* m_host;
	ScEvent* m_snap;
	int m_snapN;
	int m_keep;
	int m_uiSnap;
	int m_heard;
	int m_syncingNode;
	int m_vis[32], m_mute[32], m_solo[32], m_clef[32];

	/* 上部: スタイル + 重ねる/書き換える */
	CCustomStatic m_styleLbl, m_groupLbl;
	CCustomComboBox m_style;
	CCustomRadioButton m_modeOver, m_modeRw;

	/* 中央: GDI自由構成グラフ + 選択ノード個別設定インスペクタ */
	CCustomStatic m_secOrderLbl;
	CSecGraphCanvas m_secGraph;
	CCustomStatic m_nodeHdrLbl, m_nBarsLbl, m_nRepLbl, m_nArrLbl, m_nDArrLbl, m_nFlowLbl, m_nFormLbl, m_nFormVal;
	CCustomComboBox m_nBars, m_nRep, m_nArr, m_nDArr, m_nFlow;
	CCustomSliderCtrl m_nForm;

	/* 下部: 足し方 + Ch1メロディ専用アレンジ + 通常パート + ドラムパート + ステータス */
	CCustomStatic m_pitchLbl, m_melHarmLbl, m_melOctLbl, m_melHarmChLbl, m_melStateLbl;
	CCustomStatic m_targetLbl, m_drumLbl, m_hint, m_status;
	CCustomComboBox m_pitch, m_melHarm, m_melOct, m_melHarmCh;
	CCustomCheckBox m_melRhythm;
	CCustomCheckBox m_tgt[32], m_drm[32];
	CCustomStandardButton m_preview, m_ok, m_cancel;
	CCustomComboBox m_graph;
	CCustomStandardButton m_graphSave, m_graphLoad, m_graphRen, m_graphDel;
	CToolTipCtrl m_tip;
	wchar_t m_graphPick[SAA_GRAPH_NAME];
};

IMPLEMENT_DYNAMIC(CSasamiAutoArrangeDlg, CCustomBlurDialogExBase)

BEGIN_MESSAGE_MAP(CSasamiAutoArrangeDlg, CCustomBlurDialogExBase)
	ON_WM_SIZE()
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_MESSAGE(WM_SAA_NODE_SEL, OnNodeSelected)
	ON_BN_CLICKED(IDC_SAA_PREVIEW, OnPreview)
	ON_BN_CLICKED(IDC_SAA_GRAPH_SAVE, OnGraphSave)
	ON_BN_CLICKED(IDC_SAA_GRAPH_LOAD, OnGraphLoad)
	ON_BN_CLICKED(IDC_SAA_GRAPH_REN, OnGraphRename)
	ON_BN_CLICKED(IDC_SAA_GRAPH_DEL, OnGraphDelete)
	ON_CBN_SELCHANGE(IDC_SAA_GRAPH, OnGraphPick)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_SAA_TGT_BASE, IDC_SAA_TGT_BASE + 31, OnTgtChClicked)
	ON_CONTROL_RANGE(BN_CLICKED, IDC_SAA_DRM_BASE, IDC_SAA_DRM_BASE + 31, OnDrmChClicked)
	ON_CBN_SELCHANGE(IDC_SAA_STYLE, OnStyleChanged)
	ON_CBN_SELCHANGE(IDC_SAA_NBARS, OnNodePropChanged)
	ON_CBN_SELCHANGE(IDC_SAA_NREP, OnNodePropChanged)
	ON_CBN_SELCHANGE(IDC_SAA_NARR, OnNodePropChanged)
	ON_CBN_SELCHANGE(IDC_SAA_NDARR, OnNodePropChanged)
	ON_CBN_SELCHANGE(IDC_SAA_NFLOW, OnNodePropChanged)
	ON_WM_HSCROLL()
	ON_BN_CLICKED(IDOK, OnOK)
	ON_BN_CLICKED(IDCANCEL, OnCancel)
	ON_WM_SYSCOMMAND()
	ON_WM_CLOSE()
END_MESSAGE_MAP()

static const int kNodeBarChoices[] = { 1, 2, 4, 8, 12, 16, 24, 32, 48, 64 };
static const int kNodeBarCount = (int)(sizeof(kNodeBarChoices) / sizeof(kNodeBarChoices[0]));

CSasamiAutoArrangeDlg::CSasamiAutoArrangeDlg(const ScAutoArrangeHost* host, CWnd* parent)
	: CCustomBlurDialogExBase(IDD_SASAMI_AUTO_ARRANGE, parent)
	, m_host(host), m_snap(NULL), m_snapN(0), m_keep(0), m_uiSnap(0), m_heard(0), m_syncingNode(0)
{
	m_graphPick[0] = 0;
}

int CSasamiAutoArrangeDlg::NumCh() const
{
	int n = (m_host && m_host->ui && m_host->ui->trackCount > 0) ? m_host->ui->trackCount : (m_host && m_host->isFm ? SC_FM_TOTAL : 16);
	if (n < 1) n = 1;
	if (n > 32) n = 32;
	return n;
}

void CSasamiAutoArrangeDlg::Say(const wchar_t* s)
{
	if (m_status.GetSafeHwnd()) m_status.SetWindowText(s ? s : L"");
}

void CSasamiAutoArrangeDlg::NormGraphName(wchar_t* dst, int cap, const wchar_t* src) const
{
	if (!dst || cap < 2) return;
	dst[0] = 0;
	if (!src) return;
	while (*src == L' ' || *src == L'\t') src++;
	int n = 0;
	while (src[n] && n < cap - 1) { dst[n] = src[n]; n++; }
	while (n > 0 && (dst[n - 1] == L' ' || dst[n - 1] == L'\t')) n--;
	dst[n] = 0;
}

int CSasamiAutoArrangeDlg::FindGraphName(const SaaGraphFile* book, const wchar_t* name) const
{
	if (!book || !name || !name[0]) return -1;
	int n = book->count;
	if (n < 0) n = 0;
	if (n > SAA_GRAPH_MAX) n = SAA_GRAPH_MAX;
	for (int i = 0; i < n; i++)
		if (wcscmp(book->item[i].name, name) == 0) return i;
	return -1;
}

void CSasamiAutoArrangeDlg::DefaultGraphName(const SaaGraphFile* book, wchar_t* dst)
{
	NormGraphName(dst, SAA_GRAPH_NAME, L"基本の構成");
	if (FindGraphName(book, dst) < 0) return;
	for (int i = 2; i < 100; i++) {
		swprintf_s(dst, SAA_GRAPH_NAME, L"基本の構成 %d", i);
		if (FindGraphName(book, dst) < 0) return;
	}
	dst[0] = 0;
}

void CSasamiAutoArrangeDlg::CurrentGraphName(wchar_t* dst, int cap)
{
	wchar_t raw[128];
	raw[0] = 0;
	if (m_graph.GetSafeHwnd()) m_graph.GetWindowText(raw, 128);
	NormGraphName(dst, cap, raw);
}

int CSasamiAutoArrangeDlg::ReadGraphBook(SaaGraphFile* book)
{
	if (!book) return -1;
	memset(book, 0, sizeof(*book));
	book->magic = SAA_GRAPH_MAGIC;
	book->version = SAA_GRAPH_VER;
	CString path = DatArc_Path(SAA_GRAPH_LEAF);
	if (path.IsEmpty()) return 0;
	HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return 0;
	BYTE buf[sizeof(SaaGraphFile)];
	DWORD got = 0;
	BOOL ok = ReadFile(h, buf, (DWORD)sizeof(buf), &got, NULL);
	CloseHandle(h);
	if (!ok || got < 16) return -1;
	uint32_t magic = 0;
	int32_t ver = 0, count = 0;
	memcpy(&magic, buf, 4);
	memcpy(&ver, buf + 4, 4);
	memcpy(&count, buf + 8, 4);
	if (magic != SAA_GRAPH_MAGIC || ver != SAA_GRAPH_VER) return -1;
	if (count < 0 || count > SAA_GRAPH_MAX) return -1;
	size_t need = 16 + (size_t)count * sizeof(SaaGraphPreset);
	if ((size_t)got < need) return -1;
	book->count = count;
	if (count) memcpy(book->item, buf + 16, (size_t)count * sizeof(SaaGraphPreset));
	for (int i = 0; i < count; i++) book->item[i].name[SAA_GRAPH_NAME - 1] = 0;
	return 1;
}

int CSasamiAutoArrangeDlg::WriteGraphBook(const SaaGraphFile* book)
{
	if (!book) return -1;
	CString path = DatArc_Path(SAA_GRAPH_LEAF);
	if (path.IsEmpty()) return -1;
	SaaGraphFile out;
	memset(&out, 0, sizeof(out));
	out.magic = SAA_GRAPH_MAGIC;
	out.version = SAA_GRAPH_VER;
	out.count = book->count;
	if (out.count < 0) out.count = 0;
	if (out.count > SAA_GRAPH_MAX) out.count = SAA_GRAPH_MAX;
	if (out.count) memcpy(out.item, book->item, (size_t)out.count * sizeof(SaaGraphPreset));
	for (int i = 0; i < out.count; i++) out.item[i].name[SAA_GRAPH_NAME - 1] = 0;
	HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return -1;
	DWORD wr = 0;
	size_t nbytes = 16 + (size_t)out.count * sizeof(SaaGraphPreset);
	BOOL ok = WriteFile(h, &out, (DWORD)nbytes, &wr, NULL);
	CloseHandle(h);
	if (!ok || wr != nbytes) return -1;
	DatArc_InvalidateLeaf(SAA_GRAPH_LEAF);
	if (!DatArc_Commit(SAA_GRAPH_LEAF)) return -1;
	return 0;
}

void CSasamiAutoArrangeDlg::RefillGraphCombo(const wchar_t* selectName)
{
	if (!m_graph.GetSafeHwnd()) return;
	SaaGraphFile book;
	ReadGraphBook(&book);
	m_graph.ResetContent();
	int sel = -1;
	int n = book.count;
	if (n < 0) n = 0;
	if (n > SAA_GRAPH_MAX) n = SAA_GRAPH_MAX;
	for (int i = 0; i < n; i++) {
		const wchar_t* nm = book.item[i].name[0] ? book.item[i].name : L"（無題）";
		m_graph.AddString(nm);
		if (selectName && selectName[0] && wcscmp(book.item[i].name, selectName) == 0) sel = i;
	}
	if (sel >= 0) {
		m_graph.SetCurSel(sel);
		wcsncpy_s(m_graphPick, book.item[sel].name, _TRUNCATE);
	} else if (selectName && selectName[0]) {
		m_graph.SetWindowText(selectName);
		m_graph.SetCurSel(-1);
		wcsncpy_s(m_graphPick, selectName, _TRUNCATE);
	}
	m_graph.SetDroppedWidth(360);
}

void CSasamiAutoArrangeDlg::OnGraphPick()
{
	if (!m_graph.GetSafeHwnd()) return;
	int i = m_graph.GetCurSel();
	if (i < 0) return;
	CString s;
	m_graph.GetLBText(i, s);
	wcsncpy_s(m_graphPick, s, _TRUNCATE);
}

void CSasamiAutoArrangeDlg::OnGraphSave()
{
	SaaGraphFile book;
	if (ReadGraphBook(&book) < 0) {
		Say(LL14(L"構成の dat を読めませんでした。", L"Could not read the arrangement file.", L"Lecture impossible.", L"Lettura non riuscita.", L"No se pudo leer.", L"구성 파일을 읽지 못했습니다.", L"无法读取构成文件。", L"تعذر القراءة.", L"Не удалось прочитать.", L"Lesen fehlgeschlagen.", L"Não foi possível ler.", L"Lezen mislukt.", L"Nie można odczytać.", L"Okunamadı."));
		return;
	}
	wchar_t name[SAA_GRAPH_NAME];
	CurrentGraphName(name, SAA_GRAPH_NAME);
	if (!name[0]) DefaultGraphName(&book, name);
	if (!name[0]) {
		Say(LL14(L"これ以上保存できません。", L"No room for another arrangement.", L"Plus de place.", L"Non c'è spazio.", L"No hay sitio.", L"더 저장할 수 없습니다.", L"不能再保存。", L"لا متسع.", L"Нет места.", L"Kein Platz mehr.", L"Sem espaço.", L"Geen ruimte.", L"Brak miejsca.", L"Yer kalmadı."));
		return;
	}
	int at = FindGraphName(&book, name);
	if (at < 0) {
		if (book.count >= SAA_GRAPH_MAX) {
			Say(LL14(L"保存は32件までです。", L"32 arrangements is the limit.", L"Limite : 32.", L"Limite: 32.", L"Límite: 32.", L"32개까지입니다.", L"最多 32 个。", L"الحد 32.", L"Предел: 32.", L"Grenze: 32.", L"Limite: 32.", L"Limiet: 32.", L"Limit: 32.", L"Sınır: 32."));
			return;
		}
		at = book.count++;
	}
	memset(&book.item[at], 0, sizeof(book.item[at]));
	wcsncpy_s(book.item[at].name, name, _TRUNCATE);
	m_secGraph.CaptureGraph(&book.item[at]);
	wcsncpy_s(book.item[at].name, name, _TRUNCATE);
	if (WriteGraphBook(&book) != 0) {
		Say(LL14(L"構成を保存できませんでした。", L"Could not save the arrangement.", L"Enregistrement impossible.", L"Salvataggio non riuscito.", L"No se pudo guardar.", L"저장하지 못했습니다.", L"无法保存构成。", L"تعذر الحفظ.", L"Не удалось сохранить.", L"Speichern fehlgeschlagen.", L"Não foi possível salvar.", L"Opslaan mislukt.", L"Nie można zapisać.", L"Kaydedilemedi."));
		return;
	}
	RefillGraphCombo(name);
	wchar_t msg[160];
	swprintf_s(msg, LL14(L"「%s」を保存しました。", L"Saved \"%s\".", L"« %s » enregistré.", L"Salvato «%s».", L"Guardado «%s».", L"\"%s\" 을 저장했습니다.", L"已保存「%s」。", L"حُفظ %s.", L"Сохранено «%s».", L"„%s“ gespeichert.", L"\"%s\" salvo.", L"\"%s\" opgeslagen.", L"Zapisano „%s”.", L"\"%s\" kaydedildi."), name);
	Say(msg);
}

void CSasamiAutoArrangeDlg::OnGraphLoad()
{
	wchar_t name[SAA_GRAPH_NAME];
	CurrentGraphName(name, SAA_GRAPH_NAME);
	if (!name[0]) {
		Say(LL14(L"呼び出す名前を選んでください。", L"Choose an arrangement to load.", L"Choisissez un nom.", L"Scegli un nome.", L"Elige un nombre.", L"불러올 이름을 고르세요.", L"请选择要调用的名字。", L"اختر اسماً.", L"Выберите имя.", L"Namen wählen.", L"Escolha um nome.", L"Kies een naam.", L"Wybierz nazwę.", L"Bir ad seçin."));
		return;
	}
	SaaGraphFile book;
	if (ReadGraphBook(&book) < 0) {
		Say(LL14(L"構成の dat を読めませんでした。", L"Could not read the arrangement file.", L"Lecture impossible.", L"Lettura non riuscita.", L"No se pudo leer.", L"구성 파일을 읽지 못했습니다.", L"无法读取构成文件。", L"تعذر القراءة.", L"Не удалось прочитать.", L"Lesen fehlgeschlagen.", L"Não foi possível ler.", L"Lezen mislukt.", L"Nie można odczytać.", L"Okunamadı."));
		return;
	}
	int at = FindGraphName(&book, name);
	if (at < 0) {
		Say(LL14(L"その名前の構成はありません。", L"No arrangement has that name.", L"Nom introuvable.", L"Nome assente.", L"No existe ese nombre.", L"그 이름의 구성이 없습니다.", L"没有这个名字的构成。", L"الاسم غير موجود.", L"Такого имени нет.", L"Name nicht gefunden.", L"Nome não encontrado.", L"Naam niet gevonden.", L"Nie ma takiej nazwy.", L"Bu ad yok."));
		return;
	}
	m_secGraph.ReplaceGraph(&book.item[at]);
	wcsncpy_s(m_graphPick, name, _TRUNCATE);
	wchar_t msg[160];
	swprintf_s(msg, LL14(L"「%s」を呼び出しました。", L"Loaded \"%s\".", L"« %s » chargé.", L"Caricato «%s».", L"Cargado «%s».", L"\"%s\" 을 불러왔습니다.", L"已调用「%s」。", L"استُدعي %s.", L"Загружено «%s».", L"„%s“ geladen.", L"\"%s\" carregado.", L"\"%s\" geladen.", L"Wczytano „%s”.", L"\"%s\" çağrıldı."), name);
	Say(msg);
}

void CSasamiAutoArrangeDlg::OnGraphRename()
{
	wchar_t neu[SAA_GRAPH_NAME];
	CurrentGraphName(neu, SAA_GRAPH_NAME);
	if (!m_graphPick[0]) {
		Say(LL14(L"名前を変える構成を選んでください。", L"Choose an arrangement to rename.", L"Choisissez un nom.", L"Scegli un nome.", L"Elige un nombre.", L"이름을 바꿀 구성을 고르세요.", L"请选择要改名的构成。", L"اختر اسماً.", L"Выберите имя.", L"Namen wählen.", L"Escolha um nome.", L"Kies een naam.", L"Wybierz nazwę.", L"Bir ad seçin."));
		return;
	}
	if (!neu[0] || wcscmp(neu, m_graphPick) == 0) {
		Say(LL14(L"新しい名前を欄に書いてから、名前の変更を押してください。", L"Type the new name, then press Rename.", L"Écrivez le nouveau nom.", L"Scrivi il nuovo nome.", L"Escribe el nombre nuevo.", L"새 이름을 입력한 뒤 이름 변경을 누르세요.", L"先在栏里写下新名字。", L"اكتب الاسم الجديد.", L"Введите новое имя.", L"Neuen Namen eintippen.", L"Digite o novo nome.", L"Typ de nieuwe naam.", L"Wpisz nową nazwę.", L"Yeni adı yazın."));
		return;
	}
	SaaGraphFile book;
	if (ReadGraphBook(&book) < 0) {
		Say(LL14(L"構成の dat を読めませんでした。", L"Could not read the arrangement file.", L"Lecture impossible.", L"Lettura non riuscita.", L"No se pudo leer.", L"구성 파일을 읽지 못했습니다.", L"无法读取构成文件。", L"تعذر القراءة.", L"Не удалось прочитать.", L"Lesen fehlgeschlagen.", L"Não foi possível ler.", L"Lezen mislukt.", L"Nie można odczytać.", L"Okunamadı."));
		return;
	}
	int at = FindGraphName(&book, m_graphPick);
	if (at < 0) {
		Say(LL14(L"その名前の構成はありません。", L"No arrangement has that name.", L"Nom introuvable.", L"Nome assente.", L"No existe ese nombre.", L"그 이름의 구성이 없습니다.", L"没有这个名字的构成。", L"الاسم غير موجود.", L"Такого имени нет.", L"Name nicht gefunden.", L"Nome não encontrado.", L"Naam niet gevonden.", L"Nie ma takiej nazwy.", L"Bu ad yok."));
		return;
	}
	if (FindGraphName(&book, neu) >= 0) {
		Say(LL14(L"その名前はすでにあります。", L"That name is already used.", L"Nom déjà pris.", L"Nome già usato.", L"Ese nombre ya existe.", L"그 이름은 이미 있습니다.", L"这个名字已经有了。", L"الاسم مستخدم.", L"Имя занято.", L"Name ist vergeben.", L"Nome já usado.", L"Naam bestaat al.", L"Nazwa jest zajęta.", L"Bu ad var."));
		return;
	}
	wcsncpy_s(book.item[at].name, neu, _TRUNCATE);
	if (WriteGraphBook(&book) != 0) {
		Say(LL14(L"名前を変更できませんでした。", L"Could not rename.", L"Renommage impossible.", L"Rinomina non riuscita.", L"No se pudo renombrar.", L"이름을 바꾸지 못했습니다.", L"无法改名。", L"تعذر تغيير الاسم.", L"Не удалось переименовать.", L"Umbenennen fehlgeschlagen.", L"Não foi possível renomear.", L"Hernoemen mislukt.", L"Nie można zmienić nazwy.", L"Ad değiştirilemedi."));
		return;
	}
	RefillGraphCombo(neu);
	wchar_t msg[160];
	swprintf_s(msg, LL14(L"「%s」に名前を変えました。", L"Renamed to \"%s\".", L"Renommé en « %s ».", L"Rinominato «%s».", L"Renombrado a «%s».", L"\"%s\" 로 이름을 바꿨습니다.", L"已改名为「%s」。", L"أُعيدت التسمية إلى %s.", L"Переименовано в «%s».", L"Umbenannt in „%s“.", L"Renomeado para \"%s\".", L"Hernoemd naar \"%s\".", L"Zmieniono na „%s”.", L"Ad \"%s\" oldu."), neu);
	Say(msg);
}

void CSasamiAutoArrangeDlg::OnGraphDelete()
{
	wchar_t name[SAA_GRAPH_NAME];
	CurrentGraphName(name, SAA_GRAPH_NAME);
	if (!name[0]) wcsncpy_s(name, m_graphPick, _TRUNCATE);
	if (!name[0]) {
		Say(LL14(L"削除する構成を選んでください。", L"Choose an arrangement to delete.", L"Choisissez un nom.", L"Scegli un nome.", L"Elige un nombre.", L"삭제할 구성을 고르세요.", L"请选择要删除的构成。", L"اختر اسماً.", L"Выберите имя.", L"Namen wählen.", L"Escolha um nome.", L"Kies een naam.", L"Wybierz nazwę.", L"Bir ad seçin."));
		return;
	}
	SaaGraphFile book;
	if (ReadGraphBook(&book) < 0) {
		Say(LL14(L"構成の dat を読めませんでした。", L"Could not read the arrangement file.", L"Lecture impossible.", L"Lettura non riuscita.", L"No se pudo leer.", L"구성 파일을 읽지 못했습니다.", L"无法读取构成文件。", L"تعذر القراءة.", L"Не удалось прочитать.", L"Lesen fehlgeschlagen.", L"Não foi possível ler.", L"Lezen mislukt.", L"Nie można odczytać.", L"Okunamadı."));
		return;
	}
	int at = FindGraphName(&book, name);
	if (at < 0) {
		Say(LL14(L"その名前の構成はありません。", L"No arrangement has that name.", L"Nom introuvable.", L"Nome assente.", L"No existe ese nombre.", L"그 이름의 구성이 없습니다.", L"没有这个名字的构成。", L"الاسم غير موجود.", L"Такого имени нет.", L"Name nicht gefunden.", L"Nome não encontrado.", L"Naam niet gevonden.", L"Nie ma takiej nazwy.", L"Bu ad yok."));
		return;
	}
	for (int i = at; i + 1 < book.count; i++) book.item[i] = book.item[i + 1];
	if (book.count > 0) book.count--;
	memset(&book.item[book.count], 0, sizeof(book.item[0]));
	if (WriteGraphBook(&book) != 0) {
		Say(LL14(L"削除できませんでした。", L"Could not delete.", L"Suppression impossible.", L"Eliminazione non riuscita.", L"No se pudo borrar.", L"삭제하지 못했습니다.", L"无法删除。", L"تعذر الحذف.", L"Не удалось удалить.", L"Löschen fehlgeschlagen.", L"Não foi possível apagar.", L"Verwijderen mislukt.", L"Nie można usunąć.", L"Silinemedi."));
		return;
	}
	m_graphPick[0] = 0;
	const wchar_t* next = (book.count > 0) ? book.item[at < book.count ? at : book.count - 1].name : L"";
	RefillGraphCombo(next);
	if (!next[0] && m_graph.GetSafeHwnd()) m_graph.SetWindowText(L"");
	wchar_t msg[160];
	swprintf_s(msg, LL14(L"「%s」を削除しました。", L"Deleted \"%s\".", L"« %s » supprimé.", L"Eliminato «%s».", L"Borrado «%s».", L"\"%s\" 을 삭제했습니다.", L"已删除「%s」。", L"حُذف %s.", L"Удалено «%s».", L"„%s“ gelöscht.", L"\"%s\" apagado.", L"\"%s\" verwijderd.", L"Usunięto „%s”.", L"\"%s\" silindi."), name);
	Say(msg);
}

CSasamiAutoArrangeDlg::~CSasamiAutoArrangeDlg()
{
	if (!m_keep) Restore();
	if (m_snap) HeapFree(GetProcessHeap(), 0, m_snap);
}

void CSasamiAutoArrangeDlg::ReadOpt(ScAutoArrangeOpt* o)
{
	memset(o, 0, sizeof(*o));
	o->style = m_style.GetCurSel();
	if (o->style < 0 || o->style >= SC_AS_COUNT) o->style = SC_AS_16BEAT;
	o->jobs = SC_AJ_DRUM | SC_AJ_BASS | SC_AJ_CHORD;
	if (m_secGraph.GetSafeHwnd()) {
		if (m_secGraph.GetMelVol()) o->jobs |= SC_AJ_MEL_VOL;
		if (m_secGraph.GetMelPitch()) o->jobs |= SC_AJ_MEL_PITCH;
	}
	o->introBars = 8;
	o->breakBars = 8;
	o->endBars = 4;
	o->genBars = 16;
	o->loopBars = 16;
	o->loopTimes = 1;
	o->melBars = 16;
	o->patVar = 0;
	o->form = 0;

	/* GDIノードグラフ。矢印ごと渡し、届かないカードはジョブに数えない。 */
	if (m_secGraph.GetSafeHwnd()) {
		ScSecNodeOpt nodes[32];
		ScSecLink links[64];
		int nLink = 0;
		uint8_t reach[32];
		memset(reach, 0, sizeof(reach));
		int n = m_secGraph.ExportGraph(nodes, 32, links, 64, &nLink, reach);
		for (int i = 0; i < n; i++) {
			o->secNodes[i] = nodes[i];
			o->secSeq[i] = nodes[i].kind;
			if (!reach[i]) continue;
			if (nodes[i].kind == SC_SEC_INTRO) { o->jobs |= SC_AJ_INTRO; o->introBars = nodes[i].bars * nodes[i].repeat; }
			else if (nodes[i].kind == SC_SEC_INTER) { o->jobs |= SC_AJ_BREAK; o->breakBars = nodes[i].bars * nodes[i].repeat; }
			else if (nodes[i].kind == SC_SEC_END) { o->jobs |= SC_AJ_ENDING; o->endBars = nodes[i].bars * nodes[i].repeat; }
			else if (nodes[i].kind == SC_SEC_BODY) {
				o->genBars = nodes[i].bars;
				o->loopBars = nodes[i].bars;
				o->loopTimes = nodes[i].repeat;
				o->patVar = nodes[i].arrange;
			}
			if ((int)nodes[i].form > o->form) o->form = nodes[i].form;
		}
		for (int e = 0; e < nLink && e < 64; e++) o->secLinks[e] = links[e];
		o->secLinkN = (uint8_t)nLink;
		o->secNodeN = (uint8_t)n;
		o->secSeqN = (uint8_t)n;
	}

	int pm = m_pitch.GetCurSel();
	if (pm < 0) pm = 0;
	o->melOrnMode = pm;
	o->melHarmMode = m_melHarm.GetSafeHwnd() ? max(0, m_melHarm.GetCurSel()) : 1;
	o->melOctMode = m_melOct.GetSafeHwnd() ? max(0, m_melOct.GetCurSel()) : 1;
	o->melHarmChMode = m_melHarmCh.GetSafeHwnd() ? max(0, m_melHarmCh.GetCurSel()) : 0;
	o->melRhythmFit = (m_melRhythm.GetSafeHwnd() && m_melRhythm.GetCheck() == BST_CHECKED) ? 1 : 0;
	o->pitchMode = (o->melHarmMode > 0 || o->melOctMode > 0 || o->melOrnMode > 0) ? (o->melOctMode > 0 ? 3 : (o->melOrnMode > 0 ? 2 : 1)) : 0;
	o->isFm = m_host->isFm;
	o->curPart = m_host->curPart;
	o->defMeterN = m_host->defMeterN;
	o->defMeterD = m_host->defMeterD;
	o->defKey = m_host->defKey;
	o->ui = m_host->ui;
	o->docTempoT = m_host->tempoT;
	o->gsMap = m_host->gsMap;
	o->mode = (m_modeRw.GetSafeHwnd() && m_modeRw.GetCheck() == BST_CHECKED) ? SC_AM_REWRITE : SC_AM_OVERLAY;
	o->variation = 0;
	o->useProg = 1;
	o->seed = 1;

	const int nCh = NumCh();
	uint32_t tm = 0, dm = 0;
	for (int ch = 0; ch < nCh && ch < 32; ch++) {
		if (m_tgt[ch].GetSafeHwnd() && m_tgt[ch].GetCheck() == BST_CHECKED) tm |= (1u << ch);
		if (m_drm[ch].GetSafeHwnd() && m_drm[ch].GetCheck() == BST_CHECKED) dm |= (1u << ch);
	}
	o->targetMask = tm;
	o->drumMask = dm;
}

void CSasamiAutoArrangeDlg::SyncChExclusivity()
{
	const int fm = (m_host && m_host->isFm) ? 1 : 0;
	const int nCh = NumCh();
	for (int ch = 0; ch < nCh && ch < 32; ch++) {
		/* FM のリズムは 7 だけ。それ以外のドラム枠は選べない。 */
		if (fm && ch != 6) {
			if (m_drm[ch].GetSafeHwnd()) {
				m_drm[ch].SetCheck(BST_UNCHECKED);
				m_drm[ch].EnableWindow(FALSE);
			}
			if (m_tgt[ch].GetSafeHwnd()) m_tgt[ch].EnableWindow(TRUE);
			continue;
		}
		int tChk = (m_tgt[ch].GetSafeHwnd() && m_tgt[ch].GetCheck() == BST_CHECKED);
		int dChk = (m_drm[ch].GetSafeHwnd() && m_drm[ch].GetCheck() == BST_CHECKED);
		if (tChk && dChk) {
			if (m_drm[ch].GetSafeHwnd()) m_drm[ch].SetCheck(BST_UNCHECKED);
			dChk = 0;
		}
		if (m_drm[ch].GetSafeHwnd()) m_drm[ch].EnableWindow(!tChk);
		if (m_tgt[ch].GetSafeHwnd()) m_tgt[ch].EnableWindow(!dChk);
	}
}

void CSasamiAutoArrangeDlg::OnTgtChClicked(UINT nID)
{
	int ch = (int)(nID - IDC_SAA_TGT_BASE);
	if (ch < 0 || ch >= 32) return;
	int chk = (m_tgt[ch].GetSafeHwnd() && m_tgt[ch].GetCheck() == BST_CHECKED);
	if (m_drm[ch].GetSafeHwnd()) {
		if (chk) m_drm[ch].SetCheck(BST_UNCHECKED);
		m_drm[ch].EnableWindow(!chk);
	}
	if (ch == 0 && m_melStateLbl.GetSafeHwnd()) {
		m_melStateLbl.SetWindowText(chk
			? LL14(L"Ch1: メロディ専用アレンジ有効", L"Ch1: Melody arrange ON", L"Ch1: Arrangement mélodie ON", L"Ch1: Arrangiamento melodia ON", L"Ch1: Arreglo melodía ON", L"Ch1: 멜로디 어레인지 ON", L"Ch1: 旋律专用编曲已启用", L"Ch1: توزيع اللحن مفعل", L"Ch1: Аранж. мелодии ВКЛ", L"Ch1: Melodie-Arr. EIN", L"Ch1: Arranjo melodia ON", L"Ch1: Melodie-arr. AAN", L"Ch1: Aranżacja melodii WŁ", L"Ch1: Melodi düzeni AÇIK")
			: LL14(L"Ch1未選択（原曲バイパス中）", L"Ch1 unchecked (bypass)", L"Ch1 non coché (bypass)", L"Ch1 deselez. (bypass)", L"Ch1 sin marcar (bypass)", L"Ch1 미선택 (원곡 바이패스)", L"Ch1未勾选（原曲直通）", L"Ch1 غير محدد (تجاوز)", L"Ch1 не выбран (байпас)", L"Ch1 aus (Bypass)", L"Ch1 desmarcado (bypass)", L"Ch1 uit (bypass)", L"Ch1 odznaczony (bypass)", L"Ch1 seçili değil (bypass)"));
	}
}

void CSasamiAutoArrangeDlg::OnDrmChClicked(UINT nID)
{
	int ch = (int)(nID - IDC_SAA_DRM_BASE);
	if (ch < 0 || ch >= 32) return;
	int chk = (m_drm[ch].GetSafeHwnd() && m_drm[ch].GetCheck() == BST_CHECKED);
	if (m_tgt[ch].GetSafeHwnd()) {
		if (chk) m_tgt[ch].SetCheck(BST_UNCHECKED);
		m_tgt[ch].EnableWindow(!chk);
	}
}

void CSasamiAutoArrangeDlg::RefillNodeArrange()
{
	if (!m_nArr.GetSafeHwnd()) return;
	int st = m_style.GetCurSel();
	if (st < 0 || st >= SC_AS_COUNT) st = 0;
	int keep = m_nArr.GetCurSel();
	if (keep < 0) keep = 0;
	m_nArr.ResetContent();
	for (int p = 0; p < SC_ARRANGE_COUNT; p++) {
		wchar_t cap[96];
		ScAutoArrangeCaption(st, p, cap, 96);
		m_nArr.AddString(cap);
	}
	if (keep >= SC_ARRANGE_COUNT) keep = 0;
	m_nArr.SetCurSel(keep);
	m_nArr.SetDroppedWidth(520);
	if (m_nDArr.GetSafeHwnd()) {
		int keepD = m_nDArr.GetCurSel();
		if (keepD < 0) keepD = 0;
		m_nDArr.ResetContent();
		for (int p = 0; p < SC_ARRANGE_COUNT; p++) {
			wchar_t cap[128];
			ScAutoDrumArrangeCaption(st, p, cap, 128);
			m_nDArr.AddString(cap);
		}
		if (keepD >= SC_ARRANGE_COUNT) keepD = 0;
		m_nDArr.SetCurSel(keepD);
		m_nDArr.SetDroppedWidth(560);
	}
	if (m_groupLbl.GetSafeHwnd())
		m_groupLbl.SetWindowText(ScAutoStyleGroupName(st));
}

void CSasamiAutoArrangeDlg::UpdateNodeFormCaption()
{
	if (!m_nFormVal.GetSafeHwnd() || !m_nForm.GetSafeHwnd()) return;
	int f = m_nForm.GetPos();
	if (f < 0) f = 0;
	if (f > 100) f = 100;
	const wchar_t* nm = (f <= 0)
		? LL14(L"伴奏のみ", L"Backing", L"Accomp.", L"Solo acc.", L"Acomp.", L"반주만", L"仅伴奏", L"مرافقة", L"Аккомп.", L"Begl.", L"Acomp.", L"Begeleid.", L"Akomp.", L"Eşlik")
		: (f < 40) ? LL14(L"伴奏＋控えめ旋律", L"Backing+Soft", L"Doux", L"Soft", L"Suave", L"반주+약한멜로디", L"伴奏+轻旋律", L"لحن خفيف", L"Мягк.мел", L"Sanft", L"Suave", L"Zacht", L"Delik.", L"Hafif")
		: (f < 75) ? LL14(L"中間（歌う伴奏）", L"Mid BGM", L"Moyen", L"Medio", L"Medio", L"중간 BGM", L"中等BGM", L"وسط", L"Средний", L"Mitte", L"Médio", L"Midden", L"Środek", L"Orta")
		: LL14(L"BGM（メロディ主体）", L"Full BGM", L"BGM", L"BGM", L"BGM", L"BGM(멜로디)", L"BGM(主旋律)", L"BGM كامل", L"BGM", L"Voll-BGM", L"BGM", L"Vol BGM", L"Pełny BGM", L"Tam BGM");
	wchar_t buf[64];
	swprintf_s(buf, L"%s  %d", nm, f);
	m_nFormVal.SetWindowText(buf);
}

void CSasamiAutoArrangeDlg::SyncInspectorFromNode()
{
	m_syncingNode = 1;
	int idx = m_secGraph.GetSafeHwnd() ? m_secGraph.GetSelectedIdx() : -1;
	const CSecGraphCanvas::SgNode* nd = (idx >= 0) ? m_secGraph.GetNode(idx) : NULL;
	BOOL isLoop = (nd != NULL && nd->kind == SC_SEC_LOOP);
	BOOL en = (nd != NULL && !isLoop);
	if (m_nBars.GetSafeHwnd()) m_nBars.EnableWindow(en);
	if (m_nRep.GetSafeHwnd()) m_nRep.EnableWindow(en);
	if (m_nArr.GetSafeHwnd()) m_nArr.EnableWindow(en);
	if (m_nDArr.GetSafeHwnd()) m_nDArr.EnableWindow(en);
	if (m_nFlow.GetSafeHwnd()) m_nFlow.EnableWindow(en);
	if (m_nForm.GetSafeHwnd()) m_nForm.EnableWindow(en);

	if (m_nodeHdrLbl.GetSafeHwnd()) {
		if (isLoop) {
			wchar_t hdr[220];
			swprintf_s(hdr, LL14(
				L"選択中ノード：| ループ区切り (#%d) — ここから進行・旋律・ボイスリードを先頭へリセット（0小節）",
				L"Selected node: | loop break (#%d) — reset progression, melody and voice lead (0 bars)",
				L"Nœud : | rupture de boucle (#%d) — réinitialise progression, mélodie et voix (0 mesures)",
				L"Nodo: | stacco loop (#%d) — azzera progresso, melodia e voce (0 battute)",
				L"Nodo: | corte de bucle (#%d) — reinicia progreso, melodía y voz (0 compases)",
				L"선택 노드: | 루프 구분 (#%d) — 진행·멜로디·보이스를 처음으로 (0마디)",
				L"选中节点：| 循环分隔 (#%d) — 将进行、旋律与人声导回开头（0小节）",
				L"العقدة: | فاصل تكرار (#%d) — إعادة التقدم واللحن والصوت (0 موازير)",
				L"Узел: | разрыв цикла (#%d) — сброс хода, мелодии и вокала (0 тактов)",
				L"Knoten: | Loop-Trennung (#%d) — Verlauf, Melodie und Stimme zurück (0 Takte)",
				L"Nó: | quebra de loop (#%d) — reinicia progresso, melodia e voz (0 compassos)",
				L"Knoop: | lusonderbreking (#%d) — zet verloop, melodie en stem terug (0 maten)",
				L"Węzeł: | przerwa pętli (#%d) — reset przebiegu, melodii i głosu (0 taktów)",
				L"Düğüm: | döngü ayrımı (#%d) — ilerleme, melodi ve vokal başa (0 ölçü)"), idx + 1);
			m_nodeHdrLbl.SetWindowText(hdr);
		} else if (nd) {
			wchar_t hdr[220];
			swprintf_s(hdr, LL14(
				L"選択中ノード設定：%s (#%d) — このカードだけの小節・アレンジ・形式・曲の運び",
				L"Selected node: %s (#%d) — bars, arrange, form and flow for this card",
				L"Nœud : %s (#%d) — mesures, arrangement, forme et déroulement de cette carte",
				L"Nodo: %s (#%d) — battute, arrangiamento, forma e andamento di questa carta",
				L"Nodo: %s (#%d) — compases, arreglo, forma y curso de esta tarjeta",
				L"선택 노드: %s (#%d) — 이 카드만의 마디·어레인지·형식·진행",
				L"选中节点：%s (#%d) — 仅此卡片的小节、编曲、形式与进行",
				L"العقدة: %s (#%d) — موازير التوزيع والشكل والمسار لهذه البطاقة",
				L"Узел: %s (#%d) — такты, аранжировка, форма и ход этой карточки",
				L"Knoten: %s (#%d) — Takte, Arrangement, Form und Verlauf dieser Karte",
				L"Nó: %s (#%d) — compassos, arranjo, forma e rumo deste cartão",
				L"Knoop: %s (#%d) — maten, arrangement, vorm en verloop van deze kaart",
				L"Węzeł: %s (#%d) — takty, aranżacja, forma i przebieg tej karty",
				L"Düğüm: %s (#%d) — bu kartın ölçü, düzen, biçim ve akışı"),
				CSecGraphCanvas::KindName(nd->kind), idx + 1);
			m_nodeHdrLbl.SetWindowText(hdr);
		} else {
			m_nodeHdrLbl.SetWindowText(LL14(
				L"選択中ノード設定：（グラフ上のカードをクリックして選択）",
				L"Selected node: (click a card on the graph)",
				L"Nœud : (cliquez une carte sur le graphe)",
				L"Nodo: (fai clic su una carta nel grafo)",
				L"Nodo: (pulsa una tarjeta en el gráfico)",
				L"선택 노드: (그래프의 카드를 클릭)",
				L"选中节点：（点击图上的卡片）",
				L"العقدة: (انقر بطاقة على الرسم)",
				L"Узел: (нажмите карточку на графе)",
				L"Knoten: (Karte im Graph anklicken)",
				L"Nó: (clique num cartão no gráfico)",
				L"Knoop: (klik een kaart op de grafiek)",
				L"Węzeł: (kliknij kartę na grafie)",
				L"Düğüm: (grafikteki karta tıklayın)"));
		}
	}
	if (nd && !isLoop) {
		int bi = 0;
		for (int k = 0; k < kNodeBarCount; k++) if (kNodeBarChoices[k] == nd->bars) { bi = k; break; }
		if (m_nBars.GetSafeHwnd()) m_nBars.SetCurSel(bi);
		if (m_nRep.GetSafeHwnd()) m_nRep.SetCurSel(max(0, min(7, nd->repeat - 1)));
		if (m_nArr.GetSafeHwnd()) m_nArr.SetCurSel(nd->arrange & 15);
		if (m_nDArr.GetSafeHwnd()) m_nDArr.SetCurSel(nd->drumArr & 15);
		if (m_nFlow.GetSafeHwnd()) m_nFlow.SetCurSel(max(0, min(SC_MF_COUNT - 1, nd->melFlow)));
		if (m_nForm.GetSafeHwnd()) m_nForm.SetPos(max(0, min(100, nd->form)));
		UpdateNodeFormCaption();
	}
	m_syncingNode = 0;
}

void CSasamiAutoArrangeDlg::SyncNodeFromInspector()
{
	if (m_syncingNode || !m_secGraph.GetSafeHwnd()) return;
	int idx = m_secGraph.GetSelectedIdx();
	CSecGraphCanvas::SgNode* nd = m_secGraph.GetNodeMut(idx);
	if (!nd || nd->kind == SC_SEC_LOOP) return;
	int bi = m_nBars.GetSafeHwnd() ? m_nBars.GetCurSel() : 5;
	if (bi >= 0 && bi < kNodeBarCount) nd->bars = kNodeBarChoices[bi];
	int ri = m_nRep.GetSafeHwnd() ? m_nRep.GetCurSel() : 0;
	nd->repeat = (ri >= 0 && ri < 8) ? (ri + 1) : 1;
	int ai = m_nArr.GetSafeHwnd() ? m_nArr.GetCurSel() : 0;
	if (ai >= 0 && ai < SC_ARRANGE_COUNT) nd->arrange = ai;
	int di = m_nDArr.GetSafeHwnd() ? m_nDArr.GetCurSel() : 0;
	if (di >= 0 && di < SC_ARRANGE_COUNT) nd->drumArr = di;
	int fi = m_nFlow.GetSafeHwnd() ? m_nFlow.GetCurSel() : 0;
	if (fi >= 0 && fi < SC_MF_COUNT) nd->melFlow = fi;
	int fm = m_nForm.GetSafeHwnd() ? m_nForm.GetPos() : 0;
	nd->form = max(0, min(100, fm));
	UpdateNodeFormCaption();
	m_secGraph.Invalidate(FALSE);
}

LRESULT CSasamiAutoArrangeDlg::OnNodeSelected(WPARAM, LPARAM)
{
	SyncInspectorFromNode();
	return 0;
}

void CSasamiAutoArrangeDlg::OnStyleChanged()
{
	RefillNodeArrange();
}

void CSasamiAutoArrangeDlg::OnNodePropChanged()
{
	SyncNodeFromInspector();
}

void CSasamiAutoArrangeDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	if (pScrollBar && pScrollBar->GetSafeHwnd() == m_nForm.GetSafeHwnd())
		SyncNodeFromInspector();
	CCustomBlurDialogExBase::OnHScroll(nSBCode, nPos, pScrollBar);
}

void CSasamiAutoArrangeDlg::Restore()
{
	if (!m_host || !m_snap || !m_host->ev || !m_host->evCount) return;
	if (m_snapN > 0)
		memcpy(m_host->ev, m_snap, sizeof(ScEvent) * (size_t)m_snapN);
	*m_host->evCount = m_snapN;
	if (m_uiSnap && m_host->ui) {
		memcpy(m_host->ui->visible, m_vis, sizeof(m_vis));
		memcpy(m_host->ui->mute, m_mute, sizeof(m_mute));
		memcpy(m_host->ui->solo, m_solo, sizeof(m_solo));
		memcpy(m_host->ui->clef, m_clef, sizeof(m_clef));
	}
}

int CSasamiAutoArrangeDlg::ApplyNow(ScAutoArrangeResult* r)
{
	Restore();
	ScAutoArrangeOpt opt;
	ReadOpt(&opt);
	int had = (opt.targetMask != 0 || opt.drumMask != 0);
	int err = ScAutoArrangeApply(m_host->ev, m_host->evCount, m_host->evMax, &opt, r);
	if (had && r && err == SC_AE_OK) {
		const int nCh = NumCh();
		for (int ch = 0; ch < nCh && ch < 32; ch++) {
			const uint32_t bit = 1u << ch;
			/* 今回鳴らなかった ch のチェックは残す。形式 0 の ch1 は旋律待ちで無音になる。 */
			if ((r->usedDrum & bit) && m_drm[ch].GetSafeHwnd())
				m_drm[ch].SetCheck(BST_CHECKED);
			if ((r->usedMask & bit) && !(r->usedDrum & bit) && m_tgt[ch].GetSafeHwnd())
				m_tgt[ch].SetCheck(BST_CHECKED);
			if ((r->usedDrum & bit) && m_tgt[ch].GetSafeHwnd())
				m_tgt[ch].SetCheck(BST_UNCHECKED);
		}
		SyncChExclusivity();
	}
	return err;
}

void CSasamiAutoArrangeDlg::ShowResult(const ScAutoArrangeResult& r)
{
	if (m_status.GetSafeHwnd())
		m_status.SetWindowText(r.msg);
}

BOOL CSasamiAutoArrangeDlg::OnInitDialog()
{
	CCustomBlurDialogExBase::OnInitDialog();
	ModifyStyle(0, WS_CLIPCHILDREN);
	EnableAero(FALSE);
	SetWindowText(LL14(L"自動伴奏", L"Auto accompaniment", L"Accompagnement auto", L"Accompagnamento auto", L"Acompañamiento auto",
		L"자동 반주", L"自动伴奏", L"مرافقة تلقائية", L"Автоаккомпанемент", L"Auto-Begleitung", L"Acompanhamento auto", L"Auto-begeleiding", L"Automatyczny akompaniament", L"Otomatik eşlik"));
	if (!m_host || !m_host->ev || !m_host->evCount || *m_host->evCount < 0) {
		EndDialog(IDCANCEL);
		return TRUE;
	}
	m_snapN = *m_host->evCount;
	m_snap = (ScEvent*)HeapAlloc(GetProcessHeap(), 0, sizeof(ScEvent) * (size_t)(m_snapN > 0 ? m_snapN : 1));
	if (!m_snap) {
		EndDialog(IDCANCEL);
		return TRUE;
	}
	if (m_snapN > 0)
		memcpy(m_snap, m_host->ev, sizeof(ScEvent) * (size_t)m_snapN);
	if (m_host->ui) {
		memcpy(m_vis, m_host->ui->visible, sizeof(m_vis));
		memcpy(m_mute, m_host->ui->mute, sizeof(m_mute));
		memcpy(m_solo, m_host->ui->solo, sizeof(m_solo));
		memcpy(m_clef, m_host->ui->clef, sizeof(m_clef));
		m_uiSnap = 1;
	}
	::SendMessage(m_hWnd, WM_SETREDRAW, FALSE, 0);

	CRect z(0, 0, 10, 10);
	const DWORD stStyle = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_LEFT | SS_ENDELLIPSIS;

	/* 1. スタイル（旧「パターン」を文字置換・全72スタイル） */
	m_styleLbl.Create(LL14(L"スタイル", L"Style", L"Style", L"Stile", L"Estilo", L"스타일", L"风格", L"الأسلوب", L"Стиль", L"Stil", L"Estilo", L"Stijl", L"Styl", L"Stil"),
		stStyle, z, this, IDC_SAA_LSTYLE);
	m_groupLbl.Create(L"", stStyle, z, this, IDC_SAA_LGROUP);
	m_style.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_STYLE);
	m_style.SetAeroMode(FALSE);
	for (int i = 0; i < SC_AS_COUNT; i++)
		m_style.AddString(ScAutoStyleName(i));
	m_style.SetCurSel(0);

	/* 2. 重ねる / 書き換える */
	m_modeOver.Create(LL14(L"重ねる（空きを埋める）", L"Overlay (fill gaps)", L"Superposer (combler)", L"Sovrapponi (riempi)", L"Superponer (rellenar)", L"겹치기(빈곳 채움)", L"叠加(填空)", L"تركيب (ملء الفراغ)", L"Наложить (заполнить)", L"Überlagern (Lücken)", L"Sobrepor (preencher)", L"Overlay (gaten)", L"Nałóż (wypełnij)", L"Üst üste (boşluk)"),
		WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, z, this, IDC_SAA_MODE_OVER);
	m_modeRw.Create(LL14(L"書き換える（進行に沿って作り直す）", L"Rewrite (regen on progression)", L"Réécrire (sur la grille)", L"Riscrivi (sulla griglia)", L"Reescribir (sobre la grid)", L"재작성(진행대로)", L"改写(按进行重做)", L"إعادة كتابة (حسب التتابع)", L"Переписать (по сетке)", L"Neu schreiben (nach Folge)", L"Reescrever (pela grade)", L"Herschrijf (op schema)", L"Przepisz (wg progresji)", L"Yeniden yaz (diziye göre)"),
		WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | BS_AUTORADIOBUTTON, z, this, IDC_SAA_MODE_RW);
	m_modeOver.SetCheck(BST_CHECKED);

	/* 3. 構成順GDI拡張ノードグラフ + 選択ノード個別設定インスペクタ */
	m_secOrderLbl.Create(LL14(
		L"構成順・編曲ノードグラフ（左から配置・右端○からドラッグ接続・クリックで個別設定・右クリック削除）",
		L"Section & arrangement graph (drag from left, connect ○, click card to edit, right-click to delete)",
		L"Graphe de sections et d'arrangements (cliquez sur une carte pour modifier)",
		L"Grafo sezioni e arrangiamenti (clicca una carta per modificare)",
		L"Grafo de secciones y arreglos (clic en tarjeta para editar)",
		L"구성·편곡 노드 그래프 (카드 클릭으로 마디/어레인지/형식/흐름 개별 설정)",
		L"段落与编曲节点图（点击卡片可单独设置小节/编曲/形式/走向）",
		L"مخطط المقاطع والتوزيع (انقر على البطاقة للتعديل)",
		L"Граф секций и аранжировки (нажмите карточку для настройки)",
		L"Abschnitts- & Arrangement-Graph (Karte klicken zum Bearbeiten)",
		L"Grafo de seções e arranjos (clique no cartão para editar)",
		L"Sectie- & arrangementgrafiek (klik op kaart om te bewerken)",
		L"Graf sekcji i aranżacji (kliknij kartę, aby edytować)",
		L"Bölüm ve düzenleme grafiği (düzenlemek için karta tıkla)"),
		stStyle, z, this, IDC_SAA_LSECORDER);
	m_secGraph.Create(CRect(0, 0, 10, 260), this, IDC_SAA_SECORDER);

	m_nodeHdrLbl.Create(L"", stStyle, z, this, IDC_SAA_LNODEHDR);
	m_nBarsLbl.Create(LL14(L"小節数", L"Bars", L"Mesures", L"Battute", L"Compases", L"마디 수", L"小节数", L"موازير", L"Такты", L"Takte", L"Compassos", L"Maten", L"Takty", L"Ölçü"), stStyle, z, this, IDC_SAA_LNBARS);
	m_nRepLbl.Create(LL14(L"回数", L"Repeat", L"Rép.", L"Rip.", L"Veces", L"횟수", L"次数", L"تكرار", L"Повтор", L"Wdh.", L"Vezes", L"Herh.", L"Powt.", L"Tekrar"), stStyle, z, this, IDC_SAA_LNREP);
	m_nArrLbl.Create(LL14(L"アレンジ（A〜P）", L"Arrange (A–P)", L"Arrangement", L"Arrangiamento", L"Arreglo", L"어레인지", L"编曲(A–P)", L"التوزيع", L"Аранжировка", L"Arrangement", L"Arranjo", L"Arrangement", L"Aranżacja", L"Düzenleme"), stStyle, z, this, IDC_SAA_LNARR);
	m_nDArrLbl.Create(LL14(L"ドラムアレンジ（D.Arr A〜P）", L"Drum arrange (D.Arr A–P)", L"Batterie (D.Arr A–P)", L"Batteria (D.Arr A–P)", L"Batería (D.Arr A–P)", L"드럼 어레인지 (D.Arr A–P)", L"鼓组编曲 (D.Arr A–P)", L"توزيع الطبل", L"Ударные (D.Arr A–P)", L"Drum-Arrangement (D.Arr A–P)", L"Bateria (D.Arr A–P)", L"Drums (D.Arr A–P)", L"Perkusja (D.Arr A–P)", L"Davul düzeni (D.Arr A–P)"), stStyle, z, this, IDC_SAA_LNDARR);
	m_nFlowLbl.Create(LL14(L"曲の運び（8パターン）", L"Melody Flow (8)", L"Allure (8)", L"Andamento (8)", L"Flujo (8)", L"곡의 흐름 (8)", L"曲子走向 (8)", L"سير اللحن (8)", L"Ход мелодии (8)", L"Melodieverlauf (8)", L"Fluxo (8)", L"Melodieverloop (8)", L"Przebieg (8)", L"Melodi akışı (8)"), stStyle, z, this, IDC_SAA_LNFLOW);
	m_nFormLbl.Create(LL14(L"形式 伴奏⇔BGM", L"Backing ⇔ BGM", L"Accomp. ⇔ BGM", L"Acc. ⇔ BGM", L"Acomp. ⇔ BGM", L"형식 반주⇔BGM", L"形式 伴奏⇔BGM", L"مرافقة ⇔ BGM", L"Акк. ⇔ BGM", L"Begl. ⇔ BGM", L"Acomp. ⇔ BGM", L"Begel. ⇔ BGM", L"Akomp. ⇔ BGM", L"Eşlik ⇔ BGM"), stStyle, z, this, IDC_SAA_LNFORM);
	m_nFormVal.Create(L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_RIGHT | SS_ENDELLIPSIS, z, this, IDC_SAA_NFORMVAL);

	m_nBars.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_NBARS);
	m_nRep.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_NREP);
	m_nArr.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_NARR);
	m_nDArr.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_NDARR);
	m_nFlow.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_NFLOW);
	m_nForm.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, CRect(0, 0, 10, 26), this, IDC_SAA_NFORM);
	m_nBars.SetAeroMode(FALSE);
	m_nRep.SetAeroMode(FALSE);
	m_nArr.SetAeroMode(FALSE);
	m_nDArr.SetAeroMode(FALSE);
	m_nFlow.SetAeroMode(FALSE);
	m_nForm.SetAeroMode(FALSE);
	m_nForm.SetMode(2);
	m_nForm.SetRange(0, 100);
	m_nForm.SetPos(0);

	for (int i = 0; i < kNodeBarCount; i++) {
		wchar_t s[32];
		_snwprintf_s(s, _TRUNCATE, LL14(L"%d小節", L"%d bars", L"%d mes.", L"%d bat.", L"%d comp.", L"%d마디", L"%d小节", L"%d", L"%d т.", L"%d T.", L"%d c.", L"%d m.", L"%d t.", L"%d ö."), kNodeBarChoices[i]);
		m_nBars.AddString(s);
	}
	for (int n = 1; n <= 8; n++) {
		wchar_t s[24];
		_snwprintf_s(s, _TRUNCATE, LL14(L"%d回", L"%dx", L"%dx", L"%dx", L"%dx", L"%d회", L"%d次", L"%dx", L"%dx", L"%d×", L"%dx", L"%dx", L"%dx", L"%dx"), n);
		m_nRep.AddString(s);
	}
	for (int f = 0; f < SC_MF_COUNT; f++)
		m_nFlow.AddString(ScAutoMelFlowName(f));
	m_nFlow.SetCurSel(0);

	/* 4. Ch1 メロディ専用アレンジ（装飾・ハモリ・オクターブ・出力先・スタイルリズム合わせ） */
	m_pitchLbl.Create(LL14(L"Ch1 装飾・しゃくり（ch1チェック時有効）", L"Ch1 Ornaments / Scoop (when Ch1 checked)", L"Ornements Ch1", L"Ornamenti Ch1", L"Adornos Ch1", L"Ch1 장식/스쿱", L"Ch1 旋律装饰／滑音", L"زخارف Ch1", L"Украшения Ch1", L"Ch1 Verzierungen", L"Ornamentos Ch1", L"Ch1 Versieringen", L"Ozdobniki Ch1", L"Ch1 Süslemeler"),
		stStyle, z, this, IDC_SAA_LPITCH);
	m_pitch.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_PITCHMODE);
	m_pitch.SetAeroMode(FALSE);
	m_pitch.AddString(LL14(L"なし（原音のまま）", L"None (original)", L"Aucun", L"Nessuno", L"Ninguno", L"없음", L"无", L"بدون", L"Нет", L"Keine", L"Nenhum", L"Geen", L"Brak", L"Yok"));
	m_pitch.AddString(LL14(L"しゃくり（前打音＋ビブラート）", L"Scoop (grace notes + vibrato)", L"Glissando + vibrato", L"Scoop + vibrato", L"Scoop + vibrato", L"스쿱(전타음+비브라토)", L"滑音（倚音＋颤音）", L"سحب + اهتزاز", L"Подъезд + вибрато", L"Scoop + Vibrato", L"Scoop + vibrato", L"Scoop + vibrato", L"Przednutka + vibrato", L"Kaydırma + vibrato"));
	m_pitch.AddString(LL14(L"装飾＋経過音＋モルデント 〰", L"Ornaments + passing + mordent", L"Ornements + passage + mordant", L"Ornamenti + passaggio + mordente", L"Adornos + paso + mordente", L"장식+경과음+모르덴트", L"装饰＋经过音＋波音", L"زخارف + مرور", L"Украшения + проходящие", L"Verzierung + Durchgang", L"Ornamentos + passagem", L"Versiering + doorgang", L"Ozdobniki + przejścia", L"Süsleme + geçiş"));
	m_pitch.AddString(LL14(L"フェイク／ブルーノート＆艶グリス", L"Fake / blue-note & sensual gliss", L"Fake / blue-note & gliss", L"Fake / blue-note & gliss", L"Fake / blue-note y gliss", L"페이크/블루노트&글리스", L"即兴花音／布鲁斯＆滑奏", L"ارتجال وسحب", L"Фейк / блюз и глисс", L"Fake / Blue-Note & Gliss", L"Fake / blue-note e gliss", L"Fake / blue-note & gliss", L"Fake / blue-note i gliss", L"Doğaçlama / gliss"));
	m_pitch.AddString(LL14(L"トリル tr ＆ じゃらん和音アクセント", L"Trill & strummed chord accents", L"Trille & accords arpégés", L"Trillo & accordi arpeggiati", L"Trino y acordes rasgueados", L"트릴 & 스트럼 화음 악센트", L"颤音与琶音和弦重音", L"تريل وكوردات", L"Трель и перебор аккордов", L"Triller & Strum-Akzente", L"Trilo e acordes dedilhados", L"Triller & strum-accenten", L"Tryl i akordy strum", L"Tril ve arpej vurgusu"));
	m_pitch.SetCurSel(2);

	m_melHarmLbl.Create(LL14(L"Ch1 ハモリ（3度／6度／3声／自動）", L"Ch1 Harmony (3rd / 6th / 3-voice)", L"Harmonie Ch1", L"Armonia Ch1", L"Armonía Ch1", L"Ch1 하모니", L"Ch1 旋律和声", L"هارموني Ch1", L"Гармония Ch1", L"Ch1 Harmonie", L"Harmonia Ch1", L"Ch1 Harmonie", L"Harmonia Ch1", L"Ch1 Armoni"),
		stStyle, z, this, IDC_SAA_LMELHARM);
	m_melHarm.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_MELHARM);
	m_melHarm.SetAeroMode(FALSE);
	m_melHarm.AddString(LL14(L"なし", L"None", L"Aucun", L"Nessuno", L"Ninguno", L"없음", L"无", L"بدون", L"Нет", L"Keine", L"Nenhum", L"Geen", L"Brak", L"Yok"));
	m_melHarm.AddString(LL14(L"スタイル自動（3度/6度/9th/琉球）", L"Style auto (3rd/6th/9th/modal)", L"Auto selon style", L"Auto stile", L"Auto estilo", L"스타일 자동", L"按风格自动和声", L"تلقائي حسب النمط", L"Авто по стилю", L"Stil-Auto", L"Auto estilo", L"Stijl-auto", L"Auto wg stylu", L"Stile göre oto"));
	m_melHarm.AddString(LL14(L"下3度ハモリ（定番）", L"Lower 3rd (classic)", L"Tierce inférieure", L"Terza inferiore", L"3ª inferior", L"아래 3도 하모니", L"下三度（经典）", L"ثالثة سفلية", L"Терция вниз", L"Unterterz", L"3ª inferior", L"Onderterts", L"Tercja w dół", L"Alt 3'lü"));
	m_melHarm.AddString(LL14(L"上3度ハモリ（華やか）", L"Upper 3rd (bright)", L"Tierce supérieure", L"Terza superiore", L"3ª superior", L"위 3도 하모니", L"上三度（华丽）", L"ثالثة علوية", L"Терция вверх", L"Oberterz", L"3ª superior", L"Boventerts", L"Tercja w górę", L"Üst 3'lü"));
	m_melHarm.AddString(LL14(L"下6度ハモリ（艶・バラード）", L"Lower 6th (sweet / ballad)", L"Sixte inférieure", L"Sesta inferiore", L"6ª inferior", L"아래 6도(발라드)", L"下六度（抒情）", L"سادسة سفلية", L"Секста вниз", L"Untersexte", L"6ª inferior", L"Ondersext", L"Seksta w dół", L"Alt 6'lı"));
	m_melHarm.AddString(LL14(L"3声コーラス（下3度＋上3度）", L"3-voice chorus (low 3rd + high 3rd)", L"Chœur 3 voix", L"Coro 3 voci", L"Coro 3 voces", L"3성 코러스", L"三声部合唱", L"كورال 3 أصوات", L"3-голосный хор", L"3-stimmiger Chor", L"Coro 3 vozes", L"3-stemmig koor", L"Chór 3-głosowy", L"3 sesli koro"));
	m_melHarm.AddString(LL14(L"強拍・長音だけハモリ（控えめ）", L"Downbeats & long notes only", L"Temps forts / longues", L"Tempi forti / lunghe", L"Tiempos fuertes / largas", L"강박/장음만 하모니", L"仅重拍与长音和声", L"النغمات الطويلة فقط", L"Только сильные/долгие", L"Nur Schwerpunkte/Lang", L"Só tempos fortes", L"Alleen accenten/lang", L"Tylko mocne/długie", L"Sadece vurgulu/uzun"));
	m_melHarm.SetCurSel(1);

	m_melOctLbl.Create(LL14(L"Ch1 オクターブ重ね", L"Ch1 Octave doubling", L"Octave Ch1", L"Ottava Ch1", L"Octava Ch1", L"Ch1 옥타브", L"Ch1 八度叠加", L"أوكتاف Ch1", L"Октава Ch1", L"Ch1 Oktave", L"Oitava Ch1", L"Ch1 Octaaf", L"Oktawa Ch1", L"Ch1 Oktav"),
		stStyle, z, this, IDC_SAA_LMELOCT);
	m_melOct.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_MELOCT);
	m_melOct.SetAeroMode(FALSE);
	m_melOct.AddString(LL14(L"なし", L"None", L"Aucun", L"Nessuno", L"Ninguno", L"없음", L"无", L"بدون", L"Нет", L"Keine", L"Nenhum", L"Geen", L"Brak", L"Yok"));
	m_melOct.AddString(LL14(L"強拍・長音だけ +1オクターブ", L"Downbeats & long notes +1 oct", L"Temps forts +1 oct", L"Tempi forti +1 ott", L"Fuertes +1 oct", L"강박/장음만 +1옥타브", L"仅重拍长音 +1八度", L"الطويلة +1 أوكتاف", L"Сильные/долгие +1 окт", L"Schwerpunkte +1 Okt", L"Fortes +1 oit", L"Accenten +1 oct", L"Mocne +1 okt", L"Vurgulu +1 oktav"));
	m_melOct.AddString(LL14(L"全音 +1オクターブ重ね（きらびやか）", L"All notes +1 octave (bright)", L"Toutes +1 octave", L"Tutte +1 ottava", L"Todas +1 octava", L"전음 +1옥타브", L"全部 +1八度（明亮）", L"الكل +1 أوكتاف", L"Все +1 октава", L"Alle +1 Oktave", L"Todas +1 oitava", L"Alles +1 octaaf", L"Wszystkie +1 okt", L"Tümü +1 oktav"));
	m_melOct.AddString(LL14(L"全音 -1オクターブ重ね（重厚）", L"All notes -1 octave (deep)", L"Toutes -1 octave", L"Tutte -1 ottava", L"Todas -1 octava", L"전음 -1옥타브", L"全部 -1八度（厚重）", L"الكل -1 أوكتاف", L"Все -1 октава", L"Alle -1 Oktave", L"Todas -1 oitava", L"Alles -1 octaaf", L"Wszystkie -1 okt", L"Tümü -1 oktav"));
	m_melOct.AddString(LL14(L"上下オクターブ重ね（壮大）", L"Both +1 & -1 octave (epic)", L"+1 et -1 octave", L"+1 e -1 ottava", L"+1 y -1 octava", L"상하 옥타브(웅장)", L"上下八度叠加（宏大）", L"+1 و -1 أوكتاف", L"+1 и -1 октава", L"+1 & -1 Oktave", L"+1 e -1 oitava", L"+1 & -1 octaaf", L"+1 i -1 oktawa", L"+1 ve -1 oktav"));
	m_melOct.AddString(LL14(L"サビ・後半盛り上げ +1オクターブ", L"Chorus / 2nd half lift +1 oct", L"Refrain +1 octave", L"Ritornello +1 ottava", L"Estribillo +1 octava", L"후렴/후반 +1옥타브", L"副歌／后半段 +1八度", L"اللازمة +1 أوكتاف", L"Припев/финал +1 окт", L"Refrain +1 Oktave", L"Refrão +1 oitava", L"Refrein +1 octaaf", L"Refren +1 oktawa", L"Nakarat +1 oktav"));
	m_melOct.SetCurSel(1);

	m_melHarmChLbl.Create(LL14(L"ハモリ／オクターブ出力先", L"Harmony / Oct output", L"Sortie harmonie", L"Uscita armonia", L"Salida armonía", L"하모니 출력 대상", L"和声／八度输出位置", L"مخرج الهارموني", L"Выход гармонии", L"Harmonie-Ausgabe", L"Saída harmonia", L"Harmonie-uitvoer", L"Wyjście harmonii", L"Armoni çıkışı"),
		stStyle, z, this, IDC_SAA_LMELHCH);
	m_melHarmCh.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, CRect(0, 0, 10, 24), this, IDC_SAA_MELHCH);
	m_melHarmCh.SetAeroMode(FALSE);
	m_melHarmCh.AddString(LL14(L"Ch1に直接重ねる（1ch完結）", L"Direct on Ch1 (polyphonic)", L"Direct sur Ch1", L"Diretto su Ch1", L"Directo en Ch1", L"Ch1에 직접 겹침", L"直接叠加到Ch1", L"مباشرة على Ch1", L"Прямо в Ch1", L"Direkt auf Ch1", L"Direto no Ch1", L"Direct op Ch1", L"Bezpośrednio na Ch1", L"Doğrudan Ch1"));
	m_melHarmCh.AddString(LL14(L"別ch（ハモリch）へ分離", L"Separate harmony ch", L"Canal harmonie séparé", L"Canale armonia separato", L"Canal armonía separado", L"별도 하모니 ch 분리", L"分离到和声通道", L"قناة هارموني منفصلة", L"Отдельный канал гармонии", L"Separater Harmonie-Kanal", L"Canal harmonia separado", L"Apart harmoniekanaal", L"Osobny kanał harmonii", L"Ayrı armoni kanalı"));
	m_melHarmCh.AddString(LL14(L"Ch1＋別ch両方で分厚く", L"Both Ch1 + separate ch", L"Ch1 + canal séparé", L"Ch1 + canale separato", L"Ch1 + canal separado", L"Ch1+별도ch 모두", L"Ch1与和声通道双重叠加", L"Ch1 وقناة منفصلة", L"Ch1 + отдельный канал", L"Ch1 + separater Kanal", L"Ch1 + canal separado", L"Ch1 + apart kanaal", L"Ch1 + osobny kanał", L"Ch1 + ayrı kanal"));
	m_melHarmCh.SetCurSel((m_host && m_host->isFm) ? 1 : 0);

	m_melStateLbl.Create(LL14(L"Ch1未選択（原曲バイパス中）", L"Ch1 unchecked (bypass)", L"Ch1 non coché (bypass)", L"Ch1 deselez. (bypass)", L"Ch1 sin marcar (bypass)", L"Ch1 미선택 (원곡 바이패스)", L"Ch1未勾选（原曲直通）", L"Ch1 غير محدد (تجاوز)", L"Ch1 не выбран (байпас)", L"Ch1 aus (Bypass)", L"Ch1 desmarcado (bypass)", L"Ch1 uit (bypass)", L"Ch1 odznaczony (bypass)", L"Ch1 seçili değil (bypass)"),
		stStyle, z, this, IDC_SAA_LMELSTATE);
	m_melRhythm.Create(LL14(L"メロディもスタイルリズムに合わせる（16ビート等）", L"Fit Ch1 rhythm to style (16-beat/swing)", L"Adapter rythme Ch1 au style", L"Adatta ritmo Ch1 allo stile", L"Ajustar ritmo Ch1 al estilo", L"멜로디도 스타일 리듬에 맞춤(16비트 등)", L"旋律也匹配风格节奏（16拍／摇摆等）", L"مطابقة إيقاع Ch1 للنمط", L"Подстроить ритм Ch1 под стиль", L"Ch1-Rhythmus an Stil anpassen", L"Ajustar ritmo Ch1 ao estilo", L"Ch1-ritme aan stijl aanpassen", L"Dopasuj rytm Ch1 do stylu", L"Ch1 ritmini stile uydur"),
		WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | BS_AUTOCHECKBOX, z, this, IDC_SAA_MELRHYTHM);
	m_melRhythm.SetAeroMode(FALSE);
	m_melRhythm.SetCheck(BST_CHECKED);

	/* 5. 通常パート & ドラムパート */
	const int fmScore = (m_host && m_host->isFm) ? 1 : 0;
	if (fmScore) {
		m_targetLbl.Create(LL14(
			L"通常パート（1–3=FM、4–6=SSG、8–10=FM、11以降=Misao。7はリズムなのでここには入れません）",
			L"Melodic parts (1–3 FM, 4–6 SSG, 8–10 FM, 11+ Misao. 7 is rhythm)",
			L"Parties mélodiques (1–3 FM, 4–6 SSG, 8–10 FM, 11+ Misao. 7 = rythme)",
			L"Parti melodiche (1–3 FM, 4–6 SSG, 8–10 FM, 11+ Misao. 7 = ritmo)",
			L"Partes melódicas (1–3 FM, 4–6 SSG, 8–10 FM, 11+ Misao. 7 = ritmo)",
			L"일반 파트(1–3 FM, 4–6 SSG, 8–10 FM, 11+ Misao. 7은 리듬)",
			L"普通声部（1–3 FM，4–6 SSG，8–10 FM，11起 Misao。7 是节奏）",
			L"أجزاء لحنية (1–3 FM، 4–6 SSG، 7 إيقاع)",
			L"Мелодические партии (1–3 FM, 4–6 SSG, 7 = ритм)",
			L"Melodie-Parts (1–3 FM, 4–6 SSG, 8–10 FM, 11+ Misao. 7 = Rhythmus)",
			L"Partes melódicas (1–3 FM, 4–6 SSG, 8–10 FM. 7 = ritmo)",
			L"Melodische partijen (1–3 FM, 4–6 SSG, 7 = ritme)",
			L"Partie melodyczne (1–3 FM, 4–6 SSG, 7 = rytm)",
			L"Melodik partiler (1–3 FM, 4–6 SSG, 7 = ritim)"),
			stStyle, z, this, IDC_SAA_LTARGET);
		m_drumLbl.Create(LL14(
			L"リズムパートは 7 だけ（YM2608 の BD/SD/TOP/HH/TOM/RIM）。10 は FM6 で、ドラムではありません",
			L"Rhythm is channel 7 only (YM2608 BD/SD/TOP/HH/TOM/RIM). 10 is FM6, not drums",
			L"Le rythme est seulement le canal 7. 10 est FM6",
			L"Il ritmo è solo il canale 7. 10 è FM6",
			L"El ritmo es solo el canal 7. 10 es FM6",
			L"리듬은 7번만 (YM2608). 10은 FM6",
			L"节奏只有 7（YM2608）。10 是 FM6，不是鼓",
			L"الإيقاع هو 7 فقط. 10 هو FM6",
			L"Ритм только канал 7. 10 — это FM6",
			L"Rhythmus ist nur Kanal 7. 10 ist FM6",
			L"O ritmo é só o canal 7. 10 é FM6",
			L"Ritme is alleen kanaal 7. 10 is FM6",
			L"Rytm to tylko kanał 7. 10 to FM6",
			L"Ritim yalnızca 7. 10 FM6'dır"),
			stStyle, z, this, IDC_SAA_LDRUM);
	} else {
		m_targetLbl.Create(LL14(
			L"アレンジ対象パート（1〜32＝チャンネル。チェックしたパートに書く。未チェックなら自動）",
			L"Target parts (1–32 = channels. Checked parts get writing. None = auto)",
			L"Parties cibles (1–32 = canaux. Cochées = écriture. Aucune = auto)",
			L"Parti bersaglio (1–32 = canali. Spuntate = scrittura. Nessuna = auto)",
			L"Partes objetivo (1–32 = canales. Marcadas = escritura. Ninguna = auto)",
			L"대상 파트(1–32=채널. 체크한 파트에 기록. 미지정=자동)",
			L"编曲目标声部（1–32＝通道。勾选的声部会写入。未选＝自动）",
			L"الأجزاء الهدف (1–32 = قنوات)",
			L"Целевые партии (1–32 = каналы)",
			L"Zielstimmen (1–32 = Kanäle)",
			L"Partes alvo (1–32 = canais)",
			L"Doelpartijen (1–32 = kanalen)",
			L"Partie docelowe (1–32 = kanały)",
			L"Hedef partiler (1–32 = kanallar)"),
			stStyle, z, this, IDC_SAA_LTARGET);
		m_drumLbl.Create(LL14(
			L"ドラムを出すチャンネル（10=ドラム0のキット、11=ドラム1。11はトライアングル／クラベス／コンガ）",
			L"Drum channels (10 = kit 0, 11 = kit 1 triangle/clave/conga)",
			L"Canaux batterie (1–32, multi. GM = 10)",
			L"Canali batteria (1–32, multi. GM = 10)",
			L"Canales de batería (1–32, multi. GM = 10)",
			L"드럼 출력 채널(1–32, 복수 가능. GM은 10)",
			L"鼓输出通道（1–32，可多选。GM 一般为 10）",
			L"قنوات الطبل (1–32، GM = 10)",
			L"Каналы ударных (1–32, GM = 10)",
			L"Drum-Kanäle (1–32, GM = 10)",
			L"Canais de bateria (1–32, GM = 10)",
			L"Drumkanalen (1–32, GM = 10)",
			L"Kanały perkusji (1–32, GM = 10)",
			L"Davul kanalları (1–32, GM = 10)"),
			stStyle, z, this, IDC_SAA_LDRUM);
	}

	{
		const int nCh = NumCh();
		for (int ch = 0; ch < nCh && ch < 32; ch++) {
			wchar_t cap[8];
			_snwprintf_s(cap, _TRUNCATE, L"%d", ch + 1);
			m_tgt[ch].Create(cap, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | BS_AUTOCHECKBOX, z, this, IDC_SAA_TGT_BASE + ch);
			m_drm[ch].Create(cap, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | BS_AUTOCHECKBOX, z, this, IDC_SAA_DRM_BASE + ch);
			if (fmScore) {
				/* 1 は旋律枠。7 は RHY。それ以外の FM/SSG を伴奏の初期チェック。 */
				if (ch != 0 && ch != 6 && ch < SC_FM_CH) m_tgt[ch].SetCheck(BST_CHECKED);
				if (ch == 6) m_drm[ch].SetCheck(BST_CHECKED);
			} else {
				/* MIDI 初期値: 伴奏 ch2〜7（index 1〜6）、ドラム ch10（index 9）のみ。 */
				if (ch >= 1 && ch <= 6) m_tgt[ch].SetCheck(BST_CHECKED);
				if (ch == 9) m_drm[ch].SetCheck(BST_CHECKED);
			}
		}
	}

	m_hint.Create(fmScore ? LL14(
		L"Arr は伴奏、D.Arr はリズムの打ち方です。FM譜面のリズム音源は 7 だけに書きます。10 は FM6 です。",
		L"Arr is the backing. D.Arr is the rhythm pattern. FM rhythm is written only on 7. 10 is FM6.",
		L"Le rythme FM s'écrit seulement sur 7. 10 est FM6.",
		L"Il ritmo FM si scrive solo sul 7. 10 è FM6.",
		L"El ritmo FM se escribe solo en 7. 10 es FM6.",
		L"FM 리듬은 7번에만 씁니다. 10은 FM6입니다.",
		L"FM 节奏只写在 7。10 是 FM6。",
		L"إيقاع FM يُكتب على 7 فقط. 10 هو FM6.",
		L"Ритм FM пишется только на 7. 10 — это FM6.",
		L"FM-Rhythmus nur auf 7. 10 ist FM6.",
		L"O ritmo FM vai só no 7. 10 é FM6.",
		L"FM-ritme alleen op 7. 10 is FM6.",
		L"Rytm FM tylko na 7. 10 to FM6.",
		L"FM ritmi yalnızca 7'ye yazılır. 10 FM6'dır.")
		: LL14(
		L"Arr は伴奏、D.Arr はドラム専用です。同じスタイルでも A〜P でキック2本・スネア2本・シンバルの使い方が変わります。\nch10 はドラム0、ch11 はドラム1（トライアングル、クラベス、コンガ、アゴゴ）です。",
		L"Arr is the backing. D.Arr is the drum part, A–P, with two kicks, two snares and the full cymbal set.\nChannel 10 is drum kit 0. Channel 11 is drum kit 1 (triangle, claves, congas, agogo).",
		L"Chaque carte a ses propres réglages (mesures, arrangement A–P, BGM, allure).",
		L"Ogni carta ha le proprie impostazioni (battute, arrangiamento A–P, BGM, andamento).",
		L"Cada tarjeta tiene sus propios ajustes (compases, arreglo A–P, BGM, flujo).",
		L"각 카드마다 마디·횟수·어레인지 A–P·BGM·흐름을 개별 설정할 수 있습니다.",
		L"每张卡片可独立设置小节数、次数、编曲A–P、伴奏⇔BGM与走向。",
		L"كل بطاقة لها إعداداتها الخاصة.",
		L"Каждая карточка имеет свои настройки (такты, аранж. A–P, BGM, ход).",
		L"Jede Karte hat eigene Einstellungen (Takte, Arrangement A–P, BGM, Verlauf).",
		L"Cada cartão tem suas próprias configurações.",
		L"Elke kaart heeft eigen instellingen.",
		L"Każda karta ma własne ustawienia.",
		L"Her kartın kendi ayarları vardır."),
		WS_CHILD | WS_VISIBLE, z, this, IDC_SAA_HINT);
	m_status.Create(L"", WS_CHILD | WS_VISIBLE, z, this, IDC_SAA_STATUS);

	m_preview.Create(LL14(L"試し聴き", L"Preview", L"Écouter", L"Ascolta", L"Escuchar", L"들어보기", L"试听", L"استماع", L"Слушать", L"Anhören", L"Ouvir", L"Beluister", L"Posłuchaj", L"Dinle"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP, z, this, IDC_SAA_PREVIEW);
	m_ok.Create(LL14(L"決定", L"Apply", L"Valider", L"Applica", L"Aplicar", L"결정", L"确定", L"تطبيق", L"Применить", L"Übernehmen", L"Aplicar", L"Toepassen", L"Zastosuj", L"Uygula"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, z, this, IDOK);
	m_cancel.Create(LL14(L"キャンセル", L"Cancel", L"Annuler", L"Annulla", L"Cancelar", L"취소", L"取消", L"إلغاء", L"Отмена", L"Abbrechen", L"Cancelar", L"Annuleren", L"Anuluj", L"Vazgeç"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP, z, this, IDCANCEL);
	m_graph.Create(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWN | CBS_AUTOHSCROLL, CRect(0, 0, 10, 24), this, IDC_SAA_GRAPH);
	m_graph.SetAeroMode(FALSE);
	m_graphSave.Create(LL14(L"保存", L"Save", L"Enregistrer", L"Salva", L"Guardar", L"저장", L"保存", L"حفظ", L"Сохранить", L"Speichern", L"Salvar", L"Opslaan", L"Zapisz", L"Kaydet"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP, z, this, IDC_SAA_GRAPH_SAVE);
	m_graphLoad.Create(LL14(L"呼び出し", L"Load", L"Charger", L"Carica", L"Cargar", L"불러오기", L"调用", L"استدعاء", L"Загрузить", L"Laden", L"Carregar", L"Laden", L"Wczytaj", L"Çağır"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP, z, this, IDC_SAA_GRAPH_LOAD);
	m_graphRen.Create(LL14(L"名前の変更", L"Rename", L"Renommer", L"Rinomina", L"Renombrar", L"이름 변경", L"改名", L"تغيير الاسم", L"Переименовать", L"Umbenennen", L"Renomear", L"Hernoemen", L"Zmień nazwę", L"Adı değiştir"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP, z, this, IDC_SAA_GRAPH_REN);
	m_graphDel.Create(LL14(L"削除", L"Delete", L"Supprimer", L"Elimina", L"Borrar", L"삭제", L"删除", L"حذف", L"Удалить", L"Löschen", L"Apagar", L"Verwijderen", L"Usuń", L"Sil"),
		WS_CHILD | WS_VISIBLE | WS_TABSTOP, z, this, IDC_SAA_GRAPH_DEL);
	m_preview.SetFlat(TRUE);
	m_ok.SetFlat(TRUE);
	m_cancel.SetFlat(TRUE);
	m_graphSave.SetFlat(TRUE);
	m_graphLoad.SetFlat(TRUE);
	m_graphRen.SetFlat(TRUE);
	m_graphDel.SetFlat(TRUE);
	RefillGraphCombo(L"");

	RefillNodeArrange();

	CFont* font = GetFont();
	CWnd* kids[] = {
		&m_styleLbl, &m_groupLbl, &m_style, &m_modeOver, &m_modeRw,
		&m_secOrderLbl, &m_secGraph,
		&m_nodeHdrLbl, &m_nBarsLbl, &m_nRepLbl, &m_nArrLbl, &m_nDArrLbl, &m_nFlowLbl, &m_nFormLbl, &m_nFormVal,
		&m_nBars, &m_nRep, &m_nArr, &m_nDArr, &m_nFlow, &m_nForm,
		&m_pitchLbl, &m_pitch,
		&m_melHarmLbl, &m_melHarm, &m_melOctLbl, &m_melOct, &m_melHarmChLbl, &m_melHarmCh, &m_melStateLbl, &m_melRhythm,
		&m_targetLbl, &m_drumLbl, &m_hint, &m_status,
		&m_graph, &m_graphSave, &m_graphLoad, &m_graphRen, &m_graphDel,
		&m_preview, &m_ok, &m_cancel
	};
	for (int i = 0; i < (int)(sizeof(kids) / sizeof(kids[0])); i++)
		if (kids[i]->GetSafeHwnd() && font) kids[i]->SetFont(font);
	if (m_secGraph.GetSafeHwnd() && font) m_secGraph.SetUiFont(font);

	m_modeOver.SetAeroMode(FALSE);
	m_modeRw.SetAeroMode(FALSE);
	auto prepLbl = [](CCustomStatic& s) {
		if (!s.GetSafeHwnd()) return;
		s.SetAeroMode(FALSE);
		s.SetKeepFontHeight(TRUE);
		s.SetSolidFill(TRUE, COLOR_DIALOG_BG);
	};
	prepLbl(m_styleLbl); prepLbl(m_groupLbl); prepLbl(m_secOrderLbl);
	prepLbl(m_nodeHdrLbl); prepLbl(m_nBarsLbl); prepLbl(m_nRepLbl); prepLbl(m_nArrLbl); prepLbl(m_nDArrLbl);
	prepLbl(m_nFlowLbl); prepLbl(m_nFormLbl); prepLbl(m_nFormVal);
	prepLbl(m_pitchLbl); prepLbl(m_melHarmLbl); prepLbl(m_melOctLbl); prepLbl(m_melHarmChLbl); prepLbl(m_melStateLbl);
	prepLbl(m_targetLbl); prepLbl(m_drumLbl);
	prepLbl(m_hint); prepLbl(m_status);

	{
		const int nCh = NumCh();
		for (int ch = 0; ch < nCh && ch < 32; ch++) {
			if (m_tgt[ch].GetSafeHwnd() && font) m_tgt[ch].SetFont(font);
			if (m_drm[ch].GetSafeHwnd() && font) m_drm[ch].SetFont(font);
			if (m_tgt[ch].GetSafeHwnd()) m_tgt[ch].SetAeroMode(FALSE);
			if (m_drm[ch].GetSafeHwnd()) m_drm[ch].SetAeroMode(FALSE);
		}
	}
	SyncChExclusivity();
	SyncInspectorFromNode();

	{
		const int nCh = NumCh();
		const int grows = (nCh + 7) / 8;
		int h = 1040 + grows * 46;
		if (h < 1080) h = 1080;
		if (h > 1280) h = 1280;
		RECT work = {};
		if (SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0)) {
			int maxH = (work.bottom - work.top) - 24;
			int maxW = (work.right - work.left) - 24;
			if (maxH > 480 && h > maxH) h = maxH;
			int w = 1080;
			if (maxW > 400 && w > maxW) w = maxW;
			SetWindowPos(NULL, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
		} else {
			SetWindowPos(NULL, 0, 0, 1080, h, SWP_NOMOVE | SWP_NOZORDER);
		}
	}
	LayoutChrome();
	CenterWindow(GetParent());
	FitToWorkArea();
	LayoutChrome();
	SetupTips();
	::SendMessage(m_hWnd, WM_SETREDRAW, TRUE, 0);
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	return TRUE;
}

void CSasamiAutoArrangeDlg::LayoutChrome()
{
	if (!m_style.GetSafeHwnd()) return;
	CRect rc; GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	const int x = 16;
	int y = cap + 10;
	const int w = rc.Width() - 32;
	if (w < 120) return;
	const int col = w / 2;
	const int nCh = NumCh();
	const int gcols = 16;
	const int cellW = max(40, w / gcols);
	const int grows = (nCh + gcols - 1) / gcols;
	const int comboH = 24;
	const int labH = 20;
	const int bw = 110, bh = 28, gap = 8;
	const int footerTop = rc.Height() - 16 - bh;

	auto placeCombo = [&](CCustomComboBox& c, int cx, int cy, int cw) {
		if (!c.GetSafeHwnd()) return;
		c.ModifyStyle(0, WS_CLIPSIBLINGS);
		c.SetItemHeight(-1, 18);
		c.SetItemHeight(0, 20);
		if (cw > 0) c.SetDroppedWidth(max(cw, 180));
		c.MoveWindow(cx, cy, cw, comboH);
	};
	auto raise = [](CWnd& wnd) {
		if (wnd.GetSafeHwnd())
			wnd.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	};

	/* 1. スタイル */
	m_styleLbl.MoveWindow(x, y, 100, labH);
	m_groupLbl.MoveWindow(x + 104, y, max(40, w - 104), labH);
	y += labH + 2;
	placeCombo(m_style, x, y, w);
	y += comboH + 8;

	/* 2. 重ねる / 書き換える */
	m_modeOver.MoveWindow(x, y, col, 22);
	m_modeRw.MoveWindow(x + col, y, col, 22);
	y += 28;

	/* グラフより下の段数。アレンジと D.Arr、曲の運び・形式・Ch1装飾、Ch1ハモリ/オクターブ/リズム合わせの各段。 */
	const int inspectorH = (labH + 3) + (labH + 2 + comboH + 6) + (labH + 2 + 26 + 6) + (labH + 2 + comboH + 8);
	const int gridsH = (labH + 4 + grows * 22 + 8) * 2;
	const int hintBlock = 42 + 4 + 40;
	const int belowGraph = 8 + inspectorH + gridsH + hintBlock;
	int graphH = (footerTop - 8) - y - (labH + 2) - belowGraph;
	if (graphH < 240) graphH = 240;

	/* 3. 構成順GDI拡張ノードグラフ。空いた高さはここへ返す。 */
	m_secOrderLbl.MoveWindow(x, y, w, labH);
	y += labH + 2;
	if (m_secGraph.GetSafeHwnd()) m_secGraph.MoveWindow(x, y, w, graphH);
	y += graphH + 8;

	/* 3b. 小節・回数は短く、残りをアレンジとドラムアレンジで左右に分ける。 */
	m_nodeHdrLbl.MoveWindow(x, y, w, labH);
	y += labH + 3;
	const int gapC = 10;
	const int wBars = 132;
	const int wRep = 88;
	int rest = w - wBars - wRep - gapC * 3;
	if (rest < 160) rest = 160;
	const int wArr = rest * 42 / 100;
	const int wDArr = rest - wArr;
	const int xRep = x + wBars + gapC;
	const int xArr = xRep + wRep + gapC;
	const int xDArr = xArr + wArr + gapC;
	m_nBarsLbl.MoveWindow(x, y, wBars, labH);
	m_nRepLbl.MoveWindow(xRep, y, wRep, labH);
	m_nArrLbl.MoveWindow(xArr, y, wArr, labH);
	m_nDArrLbl.MoveWindow(xDArr, y, wDArr, labH);
	y += labH + 2;
	placeCombo(m_nBars, x, y, wBars);
	placeCombo(m_nRep, xRep, y, wRep);
	placeCombo(m_nArr, xArr, y, wArr);
	placeCombo(m_nDArr, xDArr, y, wDArr);
	if (m_nArr.GetSafeHwnd()) m_nArr.SetDroppedWidth(520);
	if (m_nDArr.GetSafeHwnd()) m_nDArr.SetDroppedWidth(640);
	y += comboH + 6;

	/* 曲の運び・形式・メロディへの足し方は1段。閉じた表示は短いので横に置く。 */
	const int gapF = 12;
	const int wFlow = (w - gapF * 2) * 30 / 100;
	const int wPitch = (w - gapF * 2) * 34 / 100;
	const int wForm = w - wFlow - wPitch - gapF * 2;
	const int xForm = x + wFlow + gapF;
	const int xPitch = xForm + wForm + gapF;
	m_nFlowLbl.MoveWindow(x, y, wFlow, labH);
	m_nFormLbl.MoveWindow(xForm, y, wForm / 2, labH);
	m_nFormVal.MoveWindow(xForm + wForm / 2, y, wForm - wForm / 2, labH);
	m_pitchLbl.MoveWindow(xPitch, y, wPitch, labH);
	y += labH + 2;
	placeCombo(m_nFlow, x, y, wFlow);
	if (m_nFlow.GetSafeHwnd()) m_nFlow.SetDroppedWidth(360);
	if (m_nForm.GetSafeHwnd()) m_nForm.MoveWindow(xForm, y, wForm, 26);
	placeCombo(m_pitch, xPitch, y, wPitch);
	if (m_pitch.GetSafeHwnd()) m_pitch.SetDroppedWidth(440);
	y += 26 + 6;

	/* 4b. Ch1 メロディ専用アレンジ行（ハモリ / オクターブ / 出力先 / リズム合わせ）被りゼロ設計 */
	{
		const int gapM = 10;
		const int wM = max(320, w - gapM * 3);
		const int wHarm = wM * 24 / 100;
		const int wOct  = wM * 24 / 100;
		const int wHCh  = wM * 22 / 100;
		const int wRhy  = wM - wHarm - wOct - wHCh;
		const int xOct  = x + wHarm + gapM;
		const int xHCh  = xOct + wOct + gapM;
		const int xRhy  = xHCh + wHCh + gapM;
		m_melHarmLbl.MoveWindow(x, y, wHarm, labH);
		m_melOctLbl.MoveWindow(xOct, y, wOct, labH);
		m_melHarmChLbl.MoveWindow(xHCh, y, wHCh, labH);
		m_melStateLbl.MoveWindow(xRhy, y, wRhy, labH);
		y += labH + 2;
		placeCombo(m_melHarm, x, y, wHarm);
		if (m_melHarm.GetSafeHwnd()) m_melHarm.SetDroppedWidth(360);
		placeCombo(m_melOct, xOct, y, wOct);
		if (m_melOct.GetSafeHwnd()) m_melOct.SetDroppedWidth(360);
		placeCombo(m_melHarmCh, xHCh, y, wHCh);
		if (m_melHarmCh.GetSafeHwnd()) m_melHarmCh.SetDroppedWidth(320);
		if (m_melRhythm.GetSafeHwnd()) m_melRhythm.MoveWindow(xRhy, y + 1, wRhy, comboH - 2);
		y += comboH + 8;
	}

	/* 5. 通常パート格子 */
	m_targetLbl.MoveWindow(x, y, w, labH);
	raise(m_targetLbl);
	y += labH + 4;
	for (int ch = 0; ch < nCh && ch < 32; ch++) {
		int r = ch / gcols, c = ch % gcols;
		if (m_tgt[ch].GetSafeHwnd())
			m_tgt[ch].MoveWindow(x + c * cellW, y + r * 22, cellW - 2, 20);
	}
	y += grows * 22 + 8;

	/* 6. ドラムパート格子 */
	m_drumLbl.MoveWindow(x, y, w, labH);
	raise(m_drumLbl);
	y += labH + 4;
	for (int ch = 0; ch < nCh && ch < 32; ch++) {
		int r = ch / gcols, c = ch % gcols;
		if (m_drm[ch].GetSafeHwnd())
			m_drm[ch].MoveWindow(x + c * cellW, y + r * 22, cellW - 2, 20);
	}
	y += grows * 22 + 8;

	/* ヒント・ステータス */
	const int statusH = 40;
	int hintH = 42;
	if (y + hintH + 6 + statusH > footerTop - 8) {
		hintH = footerTop - 8 - statusH - 6 - y;
		if (hintH < 32) hintH = 32;
	}
	m_hint.MoveWindow(x, y, w, hintH);
	y += hintH + 4;
	m_status.MoveWindow(x, y, w, statusH);

	int bx = rc.Width() - 16 - (bw * 3 + gap * 2);
	if (bx < 16) bx = 16;
	int by = footerTop;
	if (by + bh > rc.Height() - 8) by = rc.Height() - 8 - bh;
	if (by < cap + 8) by = cap + 8;
	m_preview.MoveWindow(bx, by, bw, bh);
	m_ok.MoveWindow(bx + bw + gap, by, bw, bh);
	m_cancel.MoveWindow(bx + (bw + gap) * 2, by, bw, bh);
	{
		const int sep = 28;
		const int gGap = 6;
		const int wSave = 76, wLoad = 104, wRen = 156, wDel = 76;
		const int btnRow = wSave + wLoad + wRen + wDel + gGap * 3;
		const int rightLimit = bx - sep;
		int comboW = rightLimit - x - 8 - btnRow;
		if (comboW > 360) comboW = 360;
		if (comboW < 200) comboW = 200;
		int xBtn = x + comboW + 8;
		if (xBtn + btnRow > rightLimit) {
			comboW -= (xBtn + btnRow - rightLimit);
			if (comboW < 160) comboW = 160;
			xBtn = x + comboW + 8;
		}
		placeCombo(m_graph, x, by + (bh - comboH) / 2, comboW);
		if (m_graphSave.GetSafeHwnd()) m_graphSave.MoveWindow(xBtn, by, wSave, bh);
		if (m_graphLoad.GetSafeHwnd()) m_graphLoad.MoveWindow(xBtn + wSave + gGap, by, wLoad, bh);
		if (m_graphRen.GetSafeHwnd()) m_graphRen.MoveWindow(xBtn + wSave + wLoad + gGap * 2, by, wRen, bh);
		if (m_graphDel.GetSafeHwnd()) m_graphDel.MoveWindow(xBtn + wSave + wLoad + wRen + gGap * 3, by, wDel, bh);
	}
	raise(m_graph); raise(m_graphSave); raise(m_graphLoad); raise(m_graphRen); raise(m_graphDel);
	raise(m_preview); raise(m_ok); raise(m_cancel);
	raise(m_styleLbl); raise(m_groupLbl); raise(m_secOrderLbl);
	raise(m_nodeHdrLbl); raise(m_nBarsLbl); raise(m_nRepLbl); raise(m_nArrLbl); raise(m_nDArrLbl);
	raise(m_nFlowLbl); raise(m_nFormLbl); raise(m_nFormVal);
	raise(m_pitchLbl); raise(m_melHarmLbl); raise(m_melOctLbl); raise(m_melHarmChLbl); raise(m_melStateLbl);
	raise(m_targetLbl); raise(m_drumLbl);
	ScStaffForceOpaqueKids(this);
}

void CSasamiAutoArrangeDlg::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogExBase::OnSize(nType, cx, cy);
	LayoutChrome();
}

BOOL CSasamiAutoArrangeDlg::OnEraseBkgnd(CDC* pDC)
{
	if (!pDC) return TRUE;
	CRect rc;
	GetClientRect(&rc);
	const int cap = CCC_GetCustomCaptionHeight(m_hWnd);
	if (cap > 0 && cap < rc.bottom) rc.top = cap;
	if (rc.Height() <= 0) return TRUE;
	const int saved = pDC->SaveDC();
	ScStaffExcludeChildWindows(*pDC, this);
#if CCUSTOM_AERO_SUPPORT
	CCC_FillRectAlpha(pDC->GetSafeHdc(), rc, COLOR_DIALOG_BG, 255);
#else
	pDC->FillSolidRect(&rc, COLOR_DIALOG_BG);
#endif
	pDC->RestoreDC(saved);
	return TRUE;
}

void CSasamiAutoArrangeDlg::OnPaint()
{
	CPaintDC dc(this);
	ScStaffCaptionPaintThenExclude(dc, m_hWnd);
	ScStaffExcludeChildWindows(dc, this);
}

void CSasamiAutoArrangeDlg::SetHeard(int on)
{
	m_heard = on ? 1 : 0;
	if (!m_preview.GetSafeHwnd()) return;
	if (m_heard)
		m_preview.SetWindowText(LL14(L"停止", L"Stop", L"Stop", L"Stop", L"Detener",
			L"정지", L"停止", L"إيقاف", L"Стоп", L"Stopp", L"Parar", L"Stop", L"Stop", L"Durdur"));
	else
		m_preview.SetWindowText(LL14(L"試し聴き", L"Preview", L"Écouter", L"Ascolta", L"Escuchar",
			L"들어보기", L"试听", L"استماع", L"Слушать", L"Anhören", L"Ouvir", L"Beluister", L"Posłuchaj", L"Dinle"));
}

void CSasamiAutoArrangeDlg::StopHeard()
{
	if (m_host && m_host->stop && (m_heard || ScStaffPreviewIsRunning()))
		m_host->stop(m_host->ctx);
	SetHeard(0);
}

static const wchar_t* ArrangeChTip(int ch, int isFm, int drum)
{
	if (isFm) {
		if (ch == 6)
			return drum
				? LL14(L"リズムパート（7）。YM2608 の BD / SD / TOP / HH / TOM / RIM をここだけに書きます。外すとリズムは出ません。",
					L"Rhythm part (7). YM2608 BD/SD/TOP/HH/TOM/RIM are written only here.",
					L"Partie rythme (7). YM2608 seulement ici.", L"Parte ritmo (7).", L"Parte de ritmo (7).",
					L"리듬 파트(7). YM2608 패드만 여기.", L"节奏声部（7）。只在这里写 YM2608。", L"جزء الإيقاع 7",
					L"Ритм-партия 7", L"Rhythmus-Part 7", L"Parte de ritmo 7", L"Ritme-partij 7", L"Partia rytmu 7", L"Ritim partisi 7")
				: LL14(L"7 はリズム専用です。通常のメロディには使えません。",
					L"7 is rhythm only. It cannot take a melodic part.",
					L"7 est réservé au rythme.", L"7 è solo ritmo.", L"7 es solo ritmo.",
					L"7은 리듬 전용입니다.", L"7 只用于节奏。", L"7 للإيقاع فقط",
					L"7 только для ритма", L"7 ist nur Rhythmus", L"7 é só ritmo", L"7 is alleen ritme", L"7 jest tylko rytmem", L"7 yalnızca ritim");
		if (ch >= 0 && ch < 3)
			return LL14(L"FM メロディ（1〜3）。ドラムではありません。", L"FM melody (1–3), not drums.",
				L"Mélodie FM (1–3).", L"Melodia FM (1–3).", L"Melodía FM (1–3).",
				L"FM 멜로디(1–3).", L"FM 旋律（1–3）。", L"لحن FM", L"Мелодия FM", L"FM-Melodie", L"Melodia FM", L"FM-melodie", L"Melodia FM", L"FM melodi");
		if (ch >= 3 && ch <= 5)
			return LL14(L"SSG（4〜6）。PSG のメロディです。ドラムではありません。", L"SSG (4–6). PSG melody, not drums.",
				L"SSG (4–6), mélodie PSG.", L"SSG (4–6), melodia PSG.", L"SSG (4–6), melodía PSG.",
				L"SSG(4–6). PSG 멜로디.", L"SSG（4–6），不是鼓。", L"SSG لحن", L"SSG мелодия", L"SSG-Melodie", L"Melodia SSG", L"SSG-melodie", L"Melodia SSG", L"SSG melodi");
		if (ch >= 7 && ch < SC_FM_CH)
			return LL14(L"FM メロディ（8〜10）。10 は FM6 で、GM のドラムチャンネルではありません。",
				L"FM melody (8–10). 10 is FM6, not the GM drum channel.",
				L"Mélodie FM (8–10). 10 = FM6.", L"Melodia FM (8–10). 10 = FM6.", L"Melodía FM (8–10). 10 = FM6.",
				L"FM 멜로디(8–10). 10은 FM6.", L"FM 旋律（8–10）。10 是 FM6。", L"لحن FM. 10 = FM6",
				L"Мелодия FM. 10 = FM6", L"FM-Melodie. 10 = FM6", L"Melodia FM. 10 = FM6", L"FM-melodie. 10 = FM6", L"Melodia FM. 10 = FM6", L"FM melodi. 10 = FM6");
		return LL14(L"Misao。WAV を割り当てる PCM パートです。リズムではありません。",
			L"Misao PCM part. Assign a WAV. Not rhythm.",
			L"Partie PCM Misao.", L"Parte PCM Misao.", L"Parte PCM Misao.",
			L"Misao PCM 파트.", L"Misao PCM 声部。", L"جزء Misao", L"Партия Misao", L"Misao-PCM", L"Parte Misao", L"Misao-partij", L"Partia Misao", L"Misao partisi");
	}
	if (drum && ch == 9)
		return LL14(L"GM ドラム0（チャンネル 10）。標準のドラムキットです。",
			L"GM drum kit 0 (channel 10).",
			L"Batterie GM 0 (canal 10).", L"Batteria GM 0 (canale 10).", L"Batería GM 0 (canal 10).",
			L"GM 드럼 0 (채널 10).", L"GM 鼓组 0（通道 10）。", L"طبل GM 0", L"Ударные GM 0", L"GM-Drumkit 0", L"Bateria GM 0", L"GM-drumkit 0", L"Perkusja GM 0", L"GM davul 0");
	if (drum && (ch == 10 || ch == 26))
		return LL14(L"ドラム1（チャンネル 11）。トライアングル、クラベス、コンガ、アゴゴです。",
			L"Drum kit 1 (channel 11): triangle, claves, congas, agogo.",
			L"Batterie 1 (canal 11).", L"Batteria 1 (canale 11).", L"Batería 1 (canal 11).",
			L"드럼 1 (채널 11).", L"鼓组 1（通道 11）。", L"طبل 1", L"Ударные 1", L"Drumkit 1", L"Bateria 1", L"Drumkit 1", L"Perkusja 1", L"Davul 1");
	if (drum)
		return LL14(L"この MIDI チャンネルをドラムキットとして使います。",
			L"Use this MIDI channel as a drum kit.",
			L"Utiliser ce canal comme batterie.", L"Usa questo canale come batteria.", L"Usar este canal como batería.",
			L"이 MIDI 채널을 드럼으로 사용.", L"把此 MIDI 通道当作鼓组。", L"استخدم القناة كطبل",
			L"Канал как ударные", L"Kanal als Drumkit", L"Usar canal como bateria", L"Kanaal als drumkit", L"Kanał jako perkusja", L"Kanalı davul olarak kullan");
	if (ch == 0)
		return LL14(L"Ch1（メロディ枠）。未チェック＝原曲メロディを完全バイパス。チェック時＝Ch1メロディにハモリ・オクターブ・装飾・スタイルリズム合わせを適用します（空なら自動作曲）。",
			L"Ch1 (Melody). Unchecked = bypass original melody untouched. Checked = apply melody harmony, octave, ornaments, and style rhythm fit (or compose if empty).",
			L"Ch1 (Mélodie). Décoché = bypass. Coché = arrangement mélodie.",
			L"Ch1 (Melodia). Non spuntato = bypass. Spuntato = arrangiamento melodia.",
			L"Ch1 (Melodía). Sin marcar = bypass. Marcado = arreglo de melodía.",
			L"Ch1(멜로디). 미체크=원곡 바이패스. 체크=하모니·옥타브·장식·리듬 맞춤 적용.",
			L"Ch1（旋律）。不勾选＝原曲直通；勾选＝对旋律施加和声、八度、装饰与风格节奏适配。",
			L"Ch1 (لحن). غير محدد = تجاوز، محدد = توزيع اللحن.",
			L"Ch1 (Мелодия). Снят = байпас. Отмечен = гармония, октава, украшения, ритм.",
			L"Ch1 (Melodie). Aus = Bypass. An = Harmonie, Oktave, Verzierungen & Rhythmus.",
			L"Ch1 (Melodia). Desmarcado = bypass. Marcado = arranjo de melodia.",
			L"Ch1 (Melodie). Uit = bypass. Aan = harmonie, octaaf, versiering & ritme.",
			L"Ch1 (Melodia). Odznaczony = bypass. Zaznaczony = aranżacja melodii.",
			L"Ch1 (Melodi). İşaretsiz = bypass. İşaretli = armoni, oktav, süsleme ve ritim.");
	return LL14(L"伴奏を書く MIDI チャンネルです。ドラムにはしません。",
		L"Melodic MIDI channel. Not used for drums.",
		L"Canal MIDI mélodique.", L"Canale MIDI melodico.", L"Canal MIDI melódico.",
		L"반주를 쓸 MIDI 채널.", L"写伴奏的 MIDI 通道。", L"قناة لحنية",
		L"Мелодический MIDI-канал", L"Melodie-MIDI-Kanal", L"Canal MIDI melódico", L"Melodisch MIDI-kanaal", L"Melodyczny kanał MIDI", L"Melodik MIDI kanalı");
}

void CSasamiAutoArrangeDlg::SetupTips()
{
	if (!CCustomControlUtility::BeginDialogToolTip(m_tip, this, TTS_ALWAYSTIP | TTS_NOPREFIX)) return;
	m_tip.SetDelayTime(TTDT_INITIAL, 280);
	m_tip.SetDelayTime(TTDT_RESHOW, 80);
	m_tip.SetMaxTipWidth(420);
	auto tip = [&](CWnd& w, const wchar_t* s) {
		if (!w.GetSafeHwnd() || !s || !s[0]) return;
		wchar_t cls[32] = {};
		::GetClassNameW(w.GetSafeHwnd(), cls, 32);
		if (_wcsicmp(cls, L"Static") == 0)
			w.ModifyStyle(0, SS_NOTIFY);
		m_tip.AddTool(&w, s);
	};
	const int fm = (m_host && m_host->isFm) ? 1 : 0;
	tip(m_targetLbl, fm
		? ArrangeChTip(0, 1, 0)
		: ArrangeChTip(0, 0, 0));
	tip(m_drumLbl, fm
		? ArrangeChTip(6, 1, 1)
		: ArrangeChTip(9, 0, 1));
	tip(m_hint, fm
		? ArrangeChTip(6, 1, 1)
		: ArrangeChTip(10, 0, 1));
	const int nCh = NumCh();
	for (int ch = 0; ch < nCh && ch < 32; ch++) {
		tip(m_tgt[ch], ArrangeChTip(ch, fm, 0));
		tip(m_drm[ch], ArrangeChTip(ch, fm, 1));
	}
	tip(m_pitch, L"対象パートに 1(Ch1) をチェックしたとき、Ch1メロディにしゃくり・前打音・経過音・モルデント・フェイク・トリル・じゃらん装飾を加えます。");
	tip(m_melHarm, L"対象パートに 1(Ch1) をチェックしたとき、コードとスケール（沖縄琉球音階・和風・艶9th等）に沿ったハモリを自動生成します。");
	tip(m_melOct, L"対象パートに 1(Ch1) をチェックしたとき、メロディに+1/-1オクターブ重ねを加えます。");
	tip(m_melHarmCh, L"ハモリ・オクターブをCh1に直接重ねるか、別チャンネル（ハモリch）に分離するかを選びます。FM譜面では単音保護のため自動的に別ch優先になります。");
	tip(m_melRhythm, L"ONにすると、Ch1メロディのリズムも選択スタイル（16ビート食いシンコペ・ジャズスウィング・ボサ・沖縄島唄・艶R&B等）に合わせてノリ良くアレンジします。OFFなら原曲のリズムのままハモリや装飾のみ付けます。");
}

BOOL CSasamiAutoArrangeDlg::PreTranslateMessage(MSG* pMsg)
{
	if (m_tip.GetSafeHwnd()) m_tip.RelayEvent(pMsg);
	if (pMsg && pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_SPACE) {
		StopHeard();
		return TRUE;
	}
	if (pMsg && pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE && m_heard) {
		StopHeard();
		return TRUE;
	}
	return CCustomBlurDialogExBase::PreTranslateMessage(pMsg);
}

void CSasamiAutoArrangeDlg::OnPreview()
{
	if (m_host && m_host->stop) m_host->stop(m_host->ctx);
	SetHeard(0);
	ScAutoArrangeResult r;
	memset(&r, 0, sizeof(r));
	int err = ApplyNow(&r);
	ShowResult(r);
	if (err != SC_AE_OK) {
		Restore();
		if (m_host && m_host->refresh) m_host->refresh(m_host->ctx);
		return;
	}
	if (m_host && m_host->refresh) m_host->refresh(m_host->ctx);
	if (m_host && m_host->preview) m_host->preview(m_host->ctx);
}

void CSasamiAutoArrangeDlg::OnOK()
{
	StopHeard();
	ScAutoArrangeResult r;
	memset(&r, 0, sizeof(r));
	int err = ApplyNow(&r);
	ShowResult(r);
	if (err != SC_AE_OK) {
		Restore();
		if (m_host && m_host->refresh) m_host->refresh(m_host->ctx);
		return;
	}
	if (m_host && m_host->hist)
		ScScoreHistPush(m_host->hist, m_snap, m_snapN);
	if (m_host && m_host->refresh) m_host->refresh(m_host->ctx);
	m_keep = 1;
	EndDialog(IDOK);
}

void CSasamiAutoArrangeDlg::FitToWorkArea()
{
	if (!GetSafeHwnd()) return;
	CRect rc;
	GetWindowRect(&rc);
	HMONITOR mon = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	if (!::GetMonitorInfo(mon, &mi)) return;
	CRect work(mi.rcWork);
	work.DeflateRect(8, 8);
	if (work.Width() < 200 || work.Height() < 200) return;
	int w = rc.Width();
	int h = rc.Height();
	if (w > work.Width()) w = work.Width();
	if (h > work.Height()) h = work.Height();
	int x = work.left + (work.Width() - w) / 2;
	int y = work.top + (work.Height() - h) / 2;
	SetWindowPos(NULL, x, y, w, h, SWP_NOZORDER);
}

void CSasamiAutoArrangeDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
	if ((nID & 0xFFF0) == SC_CLOSE) {
		OnCancel();
		return;
	}
	CCustomBlurDialogExBase::OnSysCommand(nID, lParam);
}

void CSasamiAutoArrangeDlg::OnClose()
{
	OnCancel();
}

void CSasamiAutoArrangeDlg::OnCancel()
{
	StopHeard();
	Restore();
	if (m_host && m_host->refresh) m_host->refresh(m_host->ctx);
	EndDialog(IDCANCEL);
}

} // namespace

int ScAutoArrangeDlgRun(const ScAutoArrangeHost* host)
{
	if (!host || !host->ev || !host->evCount) return IDCANCEL;
	CWnd* parent = host->ctx ? (CWnd*)host->ctx : NULL;
	HWND hp = (parent && parent->GetSafeHwnd()) ? parent->GetSafeHwnd() : NULL;
	if (hp) ::SendMessage(hp, WM_SETREDRAW, FALSE, 0);
	int rc = IDCANCEL;
	{
		CSasamiAutoArrangeDlg dlg(host, parent);
		rc = (int)dlg.DoModal();
	}
	if (hp && ::IsWindow(hp)) {
		::SendMessage(hp, WM_SETREDRAW, TRUE, 0);
		::InvalidateRect(hp, NULL, FALSE);
	}
	return rc;
}
