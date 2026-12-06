#pragma once

// オフラインヘルプ (oggYSEDbgm_uni_avx2.chm)
// F1 / キャプション「本」ボタン / 不足時の配置確保

#define OFFLINE_HELP_CHM_NAME _T("oggYSEDbgm_uni_avx2.chm")

// exe と同じフォルダの CHM フルパスを返す（存在しなくてもパスは組み立てる）
CString OfflineHelpGetChmPath();

// CHM が無ければ %TEMP% 展開済みからコピー、それでも無ければ ZIP を裏で取得して配置
// 既に取得中なら何もしない。UI スレッドから呼んでよい（裏スレッド起動のみ）
void OfflineHelpEnsureAvailable();

// CHM を開く。無ければ Ensure を起動して案内し、あれば HtmlHelp / ShellExecute
// preferredEn: 1=英語, 0=日本語, -1=savedata.lang（14言語のうち表示中の言語）
void OfflineHelpOpen(HWND hwndOwner, int preferredEn = -1);

// 特定トピック（例: L"sasami-composer"）を開く。失敗時は index へ
void OfflineHelpOpenTopic(HWND hwndOwner, const wchar_t* slug, int preferredEn = -1);
