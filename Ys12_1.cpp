// Ys12_1.cpp : 実装ファイル
//

#include "stdafx.h"
#include "ogg.h"
#include "Ys12_1.h"


// CYs12_1 ダイアログ

IMPLEMENT_DYNAMIC(CYs12_1, CCustomBlurDialogBase)

CYs12_1::CYs12_1(CWnd* pParent /*=NULL*/)
	: CCustomBlurDialogBase(CYs12_1::IDD, pParent)
{

}

CYs12_1::~CYs12_1()
{
}

void CYs12_1::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_LIST1, m_list);
	DDX_Control(pDX, IDOK, m_okdummy);
}

#include "CImageBase.h"
BEGIN_MESSAGE_MAP(CYs12_1, CCustomBlurDialogBase)
	ON_LBN_DBLCLK(IDC_LIST1, OnDblclkList1)
	cmn(CYs12_1);


// CYs12_1 メッセージ ハンドラ
extern CString fnn;

char tiy121[][128]={
"YS1&2OP",
"ys100 Ys -Opening-",
"ys101 FEENA",
"ys102 FOUNTAIN OF LOVE",
"ys103 THE SYONIN",
"ys104 TEARS OF SYLPH",
"ys105 FIRST STEP TOWARDS WARS",
"ys106 PALACE",
"ys107 HOLDERS OF POWER",
"ys108 PALACE OF DESTRUCTION",
"ys109 BEAT OF THE TERROR",
"ys110 TOWER OF THE SHADOW OF DEATH",
"ys111 THE LAST MOMENT OF THE DARK",
"ys112 FINAL BATTLE",
"ys113 REST IN PEACE",
"ys114 THE MORNING GROW",
"ys115 SEE YOU AGAIN",
"ys134 DEVIL'S WIND",
"ys135 SO MUCH FOR TODAY",
"ys137 RODA",
"ys138 DEPARTURE",
"ys139 OPEN YOUR HEART",
"ys140 DREAMING",
"ys141 TENSION",
"ys142 CHASE OF SHADOW",
"★オープニング"
};

char tiy121_en[][128]={
"YS1&2OP",
"ys100 Ys -Opening-",
"ys101 FEENA",
"ys102 FOUNTAIN OF LOVE",
"ys103 THE SYONIN",
"ys104 TEARS OF SYLPH",
"ys105 FIRST STEP TOWARDS WARS",
"ys106 PALACE",
"ys107 HOLDERS OF POWER",
"ys108 PALACE OF DESTRUCTION",
"ys109 BEAT OF THE TERROR",
"ys110 TOWER OF THE SHADOW OF DEATH",
"ys111 THE LAST MOMENT OF THE DARK",
"ys112 FINAL BATTLE",
"ys113 REST IN PEACE",
"ys114 THE MORNING GROW",
"ys115 SEE YOU AGAIN",
"ys134 DEVIL'S WIND",
"ys135 SO MUCH FOR TODAY",
"ys137 RODA",
"ys138 DEPARTURE",
"ys139 OPEN YOUR HEART",
"ys140 DREAMING",
"ys141 TENSION",
"ys142 CHASE OF SHADOW",
"★Opening"
};

#define YS121_ARR(SUF) static const char tiy121_##SUF[][128]
#define YS121_ARR_END ;
#define YS121_INIT "YS1&2OP","ys100 Ys -Opening-","ys101 FEENA","ys102 FOUNTAIN OF LOVE","ys103 THE SYONIN","ys104 TEARS OF SYLPH","ys105 FIRST STEP TOWARDS WARS","ys106 PALACE","ys107 HOLDERS OF POWER","ys108 PALACE OF DESTRUCTION","ys109 BEAT OF THE TERROR","ys110 TOWER OF THE SHADOW OF DEATH","ys111 THE LAST MOMENT OF THE DARK","ys112 FINAL BATTLE","ys113 REST IN PEACE","ys114 THE MORNING GROW","ys115 SEE YOU AGAIN","ys134 DEVIL'S WIND","ys135 SO MUCH FOR TODAY","ys137 RODA","ys138 DEPARTURE","ys139 OPEN YOUR HEART","ys140 DREAMING","ys141 TENSION","ys142 CHASE OF SHADOW","★Opening"
YS121_ARR(fr)={YS121_INIT} YS121_ARR_END
YS121_ARR(it)={YS121_INIT} YS121_ARR_END
YS121_ARR(es)={YS121_INIT} YS121_ARR_END
YS121_ARR(ko)={YS121_INIT} YS121_ARR_END
YS121_ARR(zh)={YS121_INIT} YS121_ARR_END
YS121_ARR(ar)={YS121_INIT} YS121_ARR_END
YS121_ARR(ru)={YS121_INIT} YS121_ARR_END
YS121_ARR(de)={YS121_INIT} YS121_ARR_END
YS121_ARR(pt)={YS121_INIT} YS121_ARR_END
YS121_ARR(nl)={YS121_INIT} YS121_ARR_END
YS121_ARR(pl)={YS121_INIT} YS121_ARR_END
YS121_ARR(tr)={YS121_INIT} YS121_ARR_END
#undef YS121_INIT
#undef YS121_ARR
#undef YS121_ARR_END

static inline CString Ys121Track(int i){ switch(savedata.lang){ case 0: return GameTrackTitle(tiy121[i]); case 1: return GameTrackTitle(tiy121_en[i]); case 2: return GameTrackTitle(tiy121_fr[i]); case 3: return GameTrackTitle(tiy121_it[i]); case 4: return GameTrackTitle(tiy121_es[i]); case 5: return GameTrackTitle(tiy121_ko[i]); case 6: return GameTrackTitle(tiy121_zh[i]); case 7: return GameTrackTitle(tiy121_ar[i]); case 8: return GameTrackTitle(tiy121_ru[i]); case 9: return GameTrackTitle(tiy121_de[i]); case 10: return GameTrackTitle(tiy121_pt[i]); case 11: return GameTrackTitle(tiy121_nl[i]); case 12: return GameTrackTitle(tiy121_pl[i]); case 13: return GameTrackTitle(tiy121_tr[i]); default: return GameTrackTitle(tiy121_en[i]); }}

CString CYs12_1::Gett(int a){
	CString s,ss;
	s=Ys121Track(a);
	if(a!=0){
		ss=s.Left(5);ss.TrimRight();
	}else ss=s;
	fnn=s.Mid(6);
	return ss;
}

/////////////////////////////////////////////////////////////////////////////
// CZWEIII メッセージ ハンドラ
void CYs12_1::OnDblclkList1() 
{
	// TODO: この位置にコントロール通知ハンドラ用のコードを追加してください
	int idx=m_list.GetItemData(m_list.GetCurSel());
	CString s;	s=Ys121Track(idx);
	if(m_list.GetItemData(m_list.GetCurSel())==0)
		ret=s;
	else{
		ret=s.Left(5); ret.TrimRight();
	}
	ret2=m_list.GetCurSel();
#if UNICODE
	if(s.Left(1)=="★"){
		fnn=s.Mid(1);
#else
	if(s.Left(2)=="★"){
		fnn=s.Mid(2);
#endif
	}else{
		if(m_list.GetItemData(m_list.GetCurSel())==0)
			fnn=s;
		else
			fnn=s.Mid(6);
	}
	EndDialog(1567);
}

BOOL CYs12_1::OnInitDialog() 
{
	CCustomBlurDialogBase::OnInitDialog();
	SetWindowText(LL14(L"Ys 12 完全版 Ys1", L"Ys I&II Complete Ys1", L"Ys I&II Intégral Ys1", L"Ys I&II Completo Ys1", L"Ys I&II Completo Ys1", L"이스 12 완전판 Ys1", L"伊苏12 完全版 Ys1", L"إيس 12 النسخة الكاملة Ys1", L"Ys 12 Полная версия Ys1", L"Ys 12 Complete Ys1", L"Ys 12 Completo Ys1", L"Ys 12 Compleet Ys1", L"Ys 12 Kompletny Ys1", L"Ys 12 Tam Sürüm Ys1"));
	SetDlgItemText(IDOK, LL14(L"閉じる", L"Close", L"Fermer", L"Chiudi", L"Cerrar", L"닫기", L"关闭", L"إغلاق", L"Закрыть", L"Schließen", L"Fechar", L"Sluiten", L"Zamknij", L"Kapat"));
	
	// TODO: この位置に初期化の補足処理を追加してください
	int dx;
	for(int i=0;i<(26);i++)
	{
		CString s;
		s=Ys121Track(i);
		dx= m_list.AddString(s);
		m_list.SetItemData(dx,i);	
	}

	m_list.SetCurSel(0);
	if(ret2!=0) 
//		if(ret>65) m_list.SetCurSel(ret);
//		else m_list.SetCurSel(ret-1);
		m_list.SetCurSel(ret2);
	m_list.SetFocus();
	return FALSE;  // コントロールにフォーカスを設定しないとき、戻り値は TRUE となります
	              // 例外: OCX プロパティ ページの戻り値は FALSE となります
}

