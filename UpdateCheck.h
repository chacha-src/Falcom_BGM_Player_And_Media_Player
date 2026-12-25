#pragma once

// 更新チェック用
#define WM_APP_UPDATE_AVAILABLE  (WM_APP + 99)
#define WM_APP_UPDATE_PEEK       (WM_APP + 100)
#define WM_APP_UPDATE_PREFS      (WM_APP + 101)

// 起動時の本体更新・Plugins アーカイブの日付確認を並列で一括先行取得する（オフライン時は即スキップ）
void UpdateCheckPrefetchStartup();

// 起動時プリフェッチ済みの Plugins.oxz/7z/zip 情報を取得（キャッシュ未使用時は false）
bool UpdateCheckGetStartupPluginsArchive(TCHAR* outUrl, int cchUrl, time_t* outModified, bool* outOffline);

// 起動時プリフェッチ済みの本体更新アーカイブ URL を取得（キャッシュ未使用時は false）
bool UpdateCheckGetCachedUpdateUrl(TCHAR* outUrl, int cchUrl, time_t* outModified);

// メイン画面を作る前に一度だけ同期確認し、更新があれば更新・再起動する
void RunStartupUpdateCheck();

/* らいらX / らいらXX 単体。起動時に RairaXexe.oxz / RairaXXexe.oxz を見て、新しければ更新して再起動する。 */
void RunRairaStartupUpdateCheck();

/* exe 隣に d3dcompiler_47.dll が無いとき更新 ZIP からサイレント取得→配置→再起動（成功時は exit） */
void EnsureD3dCompilerAvailable();

/* exe 隣に ogghost32.exe が無いとき更新 ZIP から展開→KpiHost32 削除→再起動（成功時は exit） */
void EnsureOggHost32Available();

/* 起動時サイレント更新用。自動更新と同じ CUpdateBusyWnd。オフラインなら何もしない。 */
void UpdateBusyShowCheck();
void UpdateBusyBeginFile(LPCTSTR fileName);
void UpdateBusyFileProgress(ULONGLONG done, ULONGLONG total);
void UpdateBusyShowExtract(LPCTSTR fileName);
void UpdateBusyExtractProgress(int done, int total);
void UpdateBusyCloseUi();
void UpdateBusyPumpUi();

/* 0=迷路 1=レース 2=タクティクス。画像を tacticsbgm\resource へ。UTC より新しいか、bin や png が一つでも無いときに取り直す。 */
bool EnsureBonusImages(int kind);
/* ネット確認なし。ローカルに必要 bin／png が揃っているかだけ見る（窓を先に出す判定用）。 */
bool BonusImagesLocal(int kind);
/* ネット確認なし。現在の品質設定でタクティクス BGM がローカルに揃っているかだけ見る。 */
bool TacticsBgmLocalReady();
/* タクティクス BGM がローカルに無ければ受け取る。揃っていればネット確認せずすぐ戻る。 */
bool EnsureTacticsBgmReadyForOpen();
/* おまけ／BGM の確認・ダウンロード・展開中か（二重起動抑止用）。 */
bool IsUpdateBonusBusy();
/* 受け取り進捗窓。出ていなければ NULL。 */
HWND UpdateBusyHwnd();

/* tacticsbgm\hires\*.Hires。無ければ受け取り、サーバの方が新しければ取り直す。 */
void EnsureTacticsHiresAvailable(bool refreshIfNewer);
/* 0=ogg 1=Hires。保存して、ハイレゾなら受け取ってから再生側を切り替える。 */
void TacBgmQualitySet(int hires);

// メイン画面表示後の定期更新チェックスレッドを開始
void StartUpdateCheckThread(HWND hNotifyWnd);

// 更新を実行（ダウンロード→展開→再起動）、成功時はプロセス終了
// 戻り値: true=更新実行して終了, false=失敗またはキャンセル
bool DoUpdateAndRestart();

// 「いいえ」で更新を見送ったサーバー版タイムスタンプ（再起動まで再通知しない）
void UpdateCheckDismissVersion(__int64 serverModified);
void UpdateCheckBeginPrompt();
void UpdateCheckEndPrompt(bool dismissedNo, __int64 serverModified);

// 配布 ZIP が実行中 exe より新しいか（ダイアログは出さない）
bool UpdateCheckIsNewerAvailable(__int64* outServerModified);

// 更新確認ダイアログ（はい/いいえ＋次回から尋ねない）。戻り値 IDYES / IDNO
int UpdateCheckAskUser(CWnd* parent, __int64 serverModified);
