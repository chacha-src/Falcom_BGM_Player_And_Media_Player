#include "OxzInst.h"
#include "OxzId.h"
#include "OxzLang.h"
#include "OxzWork.h"
#include "OxzExt.h"
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>

static bool OxzSetSz(HKEY root, const wchar_t* key, const wchar_t* name, const std::wstring& value);

static void OxzSetDword(HKEY root, const wchar_t* key, const wchar_t* name, DWORD value)
{
	HKEY h = NULL;
	if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &h, NULL) != ERROR_SUCCESS)
		return;
	RegSetValueExW(h, name, 0, REG_DWORD, (const BYTE*)&value, sizeof(value));
	RegCloseKey(h);
}

static void OxzStore(const wchar_t* name, const std::wstring& label, const std::wstring& command, const std::wstring& icon, int sep, int each = 0)
{
	std::wstring k = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CommandStore\\shell\\") + name;
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, k.c_str());
	if (sep) {
		OxzSetDword(HKEY_LOCAL_MACHINE, k.c_str(), L"CommandFlags", 8);
		return;
	}
	OxzSetSz(HKEY_LOCAL_MACHINE, k.c_str(), L"MUIVerb", label);
	OxzSetSz(HKEY_LOCAL_MACHINE, k.c_str(), L"Icon", icon);
	if (each) OxzSetSz(HKEY_LOCAL_MACHINE, k.c_str(), L"MultiSelectModel", L"Document");
	OxzSetSz(HKEY_LOCAL_MACHINE, (k + L"\\command").c_str(), NULL, command);
}

static void OxzCascade(const wchar_t* key, const std::wstring& label, const std::wstring& icon, const wchar_t* subs, const wchar_t* applies)
{
	OxzSetSz(HKEY_LOCAL_MACHINE, key, L"MUIVerb", label);
	OxzSetSz(HKEY_LOCAL_MACHINE, key, L"Icon", icon);
	OxzSetSz(HKEY_LOCAL_MACHINE, key, L"SubCommands", subs);
	OxzSetSz(HKEY_LOCAL_MACHINE, key, L"LegacyDisable", L"");
	if (applies) OxzSetSz(HKEY_LOCAL_MACHINE, key, L"AppliesTo", applies);
}

static bool OxzSetSz(HKEY root, const wchar_t* key, const wchar_t* name, const std::wstring& value)
{
	HKEY h = NULL;
	if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &h, NULL) != ERROR_SUCCESS)
		return false;
	LSTATUS st = RegSetValueExW(h, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
	RegCloseKey(h);
	return st == ERROR_SUCCESS;
}

static std::wstring OxzGuid(const GUID& g)
{
	wchar_t b[64];
	StringFromGUID2(g, b, 64);
	return b;
}

bool OxzIsAdmin()
{
	BOOL member = FALSE;
	SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
	PSID sid = NULL;
	if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &sid))
		return false;
	CheckTokenMembership(NULL, sid, &member);
	FreeSid(sid);
	return member ? true : false;
}

std::wstring OxzProgramDir()
{
	PWSTR p = NULL;
	std::wstring s = L"C:\\Program Files";
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, NULL, &p)) && p) {
		s = p;
		CoTaskMemFree(p);
	}
	return s + L"\\OxzGui";
}

static bool OxzCopyReplace(const std::wstring& from, const std::wstring& to)
{
	if (OxzSamePath(from, to)) return true;
	std::wstring old = to + L".old";
	DeleteFileW(old.c_str());
	MoveFileExW(to.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
	if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) return false;
	MoveFileExW(old.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
	return true;
}

static int OxzRegSz(HKEY root, const wchar_t* key, const wchar_t* name, std::wstring& out)
{
	wchar_t buf[1024];
	DWORD cb = sizeof(buf);
	out.clear();
	if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, NULL, buf, &cb) != ERROR_SUCCESS)
		return 0;
	out = buf;
	return out.empty() ? 0 : 1;
}

static int OxzFileThere(const std::wstring& path)
{
	DWORD a = GetFileAttributesW(path.c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static std::wstring OxzKnownDir(REFKNOWNFOLDERID id)
{
	PWSTR p = NULL;
	std::wstring s;
	if (SUCCEEDED(SHGetKnownFolderPath(id, 0, NULL, &p)) && p) {
		s = p;
		CoTaskMemFree(p);
	}
	return s;
}

static int OxzPathUnder(REFKNOWNFOLDERID id, const wchar_t* rel)
{
	std::wstring dir = OxzKnownDir(id);
	if (dir.empty()) return 0;
	return OxzFileThere(dir + L"\\" + rel);
}

static int OxzSevenZipHere()
{
	std::wstring p;
	if (OxzRegSz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\7-Zip", L"Path", p) && OxzFileThere(p + L"7zFM.exe")) return 1;
	if (OxzRegSz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\7-Zip", L"Path64", p) && OxzFileThere(p + L"7zFM.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFiles, L"7-Zip\\7zFM.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFilesX86, L"7-Zip\\7zFM.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFiles, L"NanaZip\\NanaZip.exe")) return 1;
	return 0;
}

static int OxzWinRarHere()
{
	std::wstring p;
	if (OxzRegSz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WinRAR", L"exe64", p) && OxzFileThere(p)) return 1;
	if (OxzRegSz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WinRAR", L"exe32", p) && OxzFileThere(p)) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFiles, L"WinRAR\\WinRAR.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFilesX86, L"WinRAR\\WinRAR.exe")) return 1;
	return 0;
}

static int OxzOtherArchiverHere()
{
	if (OxzPathUnder(FOLDERID_ProgramFiles, L"Bandizip\\Bandizip.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFilesX86, L"Bandizip\\Bandizip.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFiles, L"PeaZip\\peazip.exe")) return 1;
	if (OxzPathUnder(FOLDERID_ProgramFilesX86, L"PeaZip\\peazip.exe")) return 1;
	return 0;
}

static int OxzWindowsOwns(const wchar_t* ext)
{
	return _wcsicmp(ext, L".zip") == 0 || _wcsicmp(ext, L".cab") == 0
		|| _wcsicmp(ext, L".iso") == 0 || _wcsicmp(ext, L".wim") == 0;
}

static int OxzOwnerHere(const wchar_t* ext)
{
	if (OxzWindowsOwns(ext)) return 1;
	if (_wcsicmp(ext, L".rar") == 0) return OxzWinRarHere();
	if (_wcsicmp(ext, L".7z") == 0) return OxzSevenZipHere();
	return OxzSevenZipHere() || OxzWinRarHere() || OxzOtherArchiverHere();
}

static int OxzProgForeign(const std::wstring& id)
{
	return !id.empty() && _wcsicmp(id.c_str(), OXZ_PROGID) != 0;
}

static int OxzExtTaken(const wchar_t* ext)
{
	std::wstring id, key;
	key = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\") + ext + L"\\UserChoice";
	if (OxzRegSz(HKEY_CURRENT_USER, key.c_str(), L"ProgId", id) && OxzProgForeign(id)) return 1;
	key = std::wstring(L"Software\\Classes\\") + ext;
	if (OxzRegSz(HKEY_LOCAL_MACHINE, key.c_str(), NULL, id) && OxzProgForeign(id)) return 1;
	if (OxzRegSz(HKEY_CURRENT_USER, key.c_str(), NULL, id) && OxzProgForeign(id)) return 1;
	key += L"\\shell\\open\\command";
	if (OxzRegSz(HKEY_LOCAL_MACHINE, key.c_str(), NULL, id)) return 1;
	if (OxzRegSz(HKEY_CURRENT_USER, key.c_str(), NULL, id)) return 1;
	return 0;
}

static int OxzClaimed(const wchar_t* ext)
{
	DWORD v = 0, cb = sizeof(v);
	std::wstring key = std::wstring(OXZ_REG_LANG) + L"\\ClaimedExt";
	return RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), ext, RRF_RT_REG_DWORD, NULL, &v, &cb) == ERROR_SUCCESS && v;
}

static void OxzSetClaim(const wchar_t* ext, int on)
{
	std::wstring key = std::wstring(OXZ_REG_LANG) + L"\\ClaimedExt";
	if (!on) {
		HKEY h = NULL;
		if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_SET_VALUE, &h) == ERROR_SUCCESS) {
			RegDeleteValueW(h, ext);
			RegCloseKey(h);
		}
		return;
	}
	OxzSetDword(HKEY_LOCAL_MACHINE, key.c_str(), ext, 1);
}

static void OxzSetNone(HKEY root, const wchar_t* key, const wchar_t* name)
{
	HKEY h = NULL;
	if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &h, NULL) != ERROR_SUCCESS)
		return;
	RegSetValueExW(h, name, 0, REG_NONE, NULL, 0);
	RegCloseKey(h);
}

static int OxzIconIsOurs(const std::wstring& icon, const std::wstring& exe)
{
	return icon.find(L"OxzGui.exe") != std::wstring::npos || (!exe.empty() && icon.find(exe) != std::wstring::npos);
}

static void OxzDropIcon(const wchar_t* ext, const std::wstring& exe)
{
	std::wstring key = std::wstring(L"Software\\Classes\\") + ext + L"\\DefaultIcon";
	std::wstring icon;
	HKEY h = NULL;
	if (!OxzClaimed(ext)) return;
	if (OxzRegSz(HKEY_LOCAL_MACHINE, key.c_str(), NULL, icon) && !OxzIconIsOurs(icon, exe)) return;
	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_SET_VALUE, &h) == ERROR_SUCCESS) {
		RegDeleteValueW(h, NULL);
		RegCloseKey(h);
	}
	OxzSetClaim(ext, 0);
}

static void OxzWriteOpenWith(const std::wstring& exe)
{
	std::wstring q = OxzQuote(exe);
	std::wstring icon = L"\"" + exe + L"\",0";
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Applications\\OxzGui.exe", L"FriendlyAppName", OxzTxt(OS_ARCHIVE_DESC));
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Applications\\OxzGui.exe\\DefaultIcon", NULL, icon);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Applications\\OxzGui.exe\\shell\\open\\command", NULL, q + L" \"%1\"");
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\" OXZ_PROGID L"\\shell\\open\\command", NULL, q + L" \"%1\"");
	for (int i = 0; kOxzExtractExts[i]; ++i) {
		const wchar_t* ext = kOxzExtractExts[i];
		std::wstring cls, iconKey, cur;
		if (_wcsicmp(ext, L".oxz") == 0) continue;
		cls = std::wstring(L"Software\\Classes\\") + ext;
		OxzSetNone(HKEY_LOCAL_MACHINE, (cls + L"\\OpenWithProgids").c_str(), OXZ_PROGID);
		OxzSetSz(HKEY_LOCAL_MACHINE, (std::wstring(L"Software\\Classes\\Applications\\OxzGui.exe\\SupportedTypes\\") + ext).c_str(), NULL, L"");
		iconKey = cls + L"\\DefaultIcon";
		if (OxzExtTaken(ext) || OxzOwnerHere(ext)) {
			OxzDropIcon(ext, exe);
			continue;
		}
		if (OxzRegSz(HKEY_LOCAL_MACHINE, iconKey.c_str(), NULL, cur) && !OxzIconIsOurs(cur, exe) && !OxzClaimed(ext))
			continue;
		OxzSetSz(HKEY_LOCAL_MACHINE, iconKey.c_str(), NULL, icon);
		OxzSetClaim(ext, 1);
	}
}

static void OxzClearOpenWith(const std::wstring& exe)
{
	for (int i = 0; kOxzExtractExts[i]; ++i) {
		const wchar_t* ext = kOxzExtractExts[i];
		std::wstring key;
		HKEY h = NULL;
		if (_wcsicmp(ext, L".oxz") == 0) continue;
		OxzDropIcon(ext, exe);
		key = std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids";
		if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_SET_VALUE, &h) == ERROR_SUCCESS) {
			RegDeleteValueW(h, OXZ_PROGID);
			RegCloseKey(h);
		}
	}
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Applications\\OxzGui.exe");
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, (std::wstring(OXZ_REG_LANG) + L"\\ClaimedExt").c_str());
}

static void OxzWriteVerbs(const std::wstring& exe)
{
	std::wstring icon = L"\"" + exe + L"\",0";
	std::wstring q = OxzQuote(exe);
	std::wstring dll = OxzParent(exe) + L"\\OxzShell.dll";
	std::wstring menu = OxzGuid(CLSID_OxzMenu);
	std::wstring drag = OxzGuid(CLSID_OxzDrag);
	std::wstring drop = OxzGuid(CLSID_OxzDrop);
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\AllFilesystemObjects\\shell\\OxzPack");
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Directory\\Background\\shell\\OxzPack");
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive\\shell\\OxzExtractHere");
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive\\shell\\OxzExtractTo");
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\.oxz", NULL, OXZ_PROGID);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive", NULL, OxzTxt(OS_ARCHIVE_DESC));
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive\\DefaultIcon", NULL, icon);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive\\shell\\open\\command", NULL, q + L" \"%1\"");
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive\\shellex\\DropHandler", NULL, drop);
	OxzStore(L"OxzGui.Open", OxzTxt(OS_OPEN), q + L" \"%1\"", icon, 0);
	OxzStore(L"OxzGui.ExtractDlg", OxzTxt(OS_EXTRACT_DLG), q + L" /extractdlg \"%1\"", icon, 0);
	OxzStore(L"OxzGui.Here", OxzTxt(OS_SHELL_HERE), q + L" /exthere \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.To", OxzTxt(OS_SHELL_TO), q + L" /extractto \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.Test", OxzTxt(OS_TEST), q + L" /test \"%1\"", icon, 0);
	OxzStore(L"OxzGui.SepConv", L"", L"", icon, 1);
	OxzStore(L"OxzGui.ToOxz", OxzTxt(OS_TO_OXZ), q + L" /convto oxz \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.ToZip", OxzTxt(OS_TO_ZIP), q + L" /convto zip \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.ToTar", OxzTxt(OS_TO_TAR), q + L" /convto tar \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.To7z", OxzTxt(OS_TO_7Z), q + L" /convto 7z \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.Sep", L"", L"", icon, 1);
	OxzStore(L"OxzGui.CompressDlg", OxzTxt(OS_COMPRESS_DLG), q + L" /editlist \"%1\"", icon, 0);
	OxzStore(L"OxzGui.Compress", OxzTxt(OS_SHELL_PACK), q + L" /packone \"%1\"", icon, 0);
	OxzStore(L"OxzGui.PackEach", OxzTxt(OS_PACK_EACH), q + L" /packone \"%1\"", icon, 0, 1);
	OxzStore(L"OxzGui.CompressDlgDir", OxzTxt(OS_COMPRESS_DLG), q + L" /editlist \"%V\"", icon, 0);
	OxzStore(L"OxzGui.CompressDir", OxzTxt(OS_SHELL_PACK), q + L" /packdir \"%V\"", icon, 0);
	std::wstring skip;
	for (int i = 0; kOxzExtractExts[i]; ++i) {
		if (!skip.empty()) skip += L" AND ";
		skip += L"System.FileExtension:<>\"";
		skip += kOxzExtractExts[i];
		skip += L"\"";
		if (_wcsicmp(kOxzExtractExts[i], L".oxz") == 0) continue;
		std::wstring assoc = std::wstring(L"Software\\Classes\\SystemFileAssociations\\") + kOxzExtractExts[i] + L"\\shell\\Oxz";
		OxzCascade(assoc.c_str(), OxzTxt(OS_MENU), icon, L"OxzGui.Open;OxzGui.ExtractDlg;OxzGui.Here;OxzGui.To;OxzGui.Test;OxzGui.SepConv;OxzGui.ToOxz;OxzGui.ToZip;OxzGui.ToTar;OxzGui.To7z;OxzGui.Sep;OxzGui.CompressDlg;OxzGui.Compress;OxzGui.PackEach", NULL);
	}
	OxzCascade(L"Software\\Classes\\AllFilesystemObjects\\shell\\Oxz", OxzTxt(OS_MENU), icon, L"OxzGui.CompressDlg;OxzGui.Compress;OxzGui.PackEach", skip.c_str());
	OxzCascade(L"Software\\Classes\\OxzArchive\\shell\\Oxz", OxzTxt(OS_MENU), icon, L"OxzGui.Open;OxzGui.ExtractDlg;OxzGui.Here;OxzGui.To;OxzGui.Test;OxzGui.SepConv;OxzGui.ToOxz;OxzGui.ToZip;OxzGui.ToTar;OxzGui.To7z;OxzGui.Sep;OxzGui.CompressDlg;OxzGui.Compress;OxzGui.PackEach", NULL);
	OxzCascade(L"Software\\Classes\\Directory\\Background\\shell\\Oxz", OxzTxt(OS_MENU), icon, L"OxzGui.CompressDlgDir;OxzGui.CompressDir", NULL);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\AllFilesystemObjects\\shellex\\ContextMenuHandlers\\Oxz", NULL, menu);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Directory\\Background\\shellex\\ContextMenuHandlers\\Oxz", NULL, menu);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Directory\\shellex\\DragDropHandlers\\Oxz", NULL, drag);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Drive\\shellex\\DragDropHandlers\\Oxz", NULL, drag);
	OxzSetSz(HKEY_LOCAL_MACHINE, L"Software\\Classes\\Folder\\shellex\\DragDropHandlers\\Oxz", NULL, drag);
	const GUID* ids[] = { &CLSID_OxzPack, &CLSID_OxzHere, &CLSID_OxzTo, &CLSID_OxzDrop, &CLSID_OxzMenu, &CLSID_OxzDrag };
	for (int i = 0; i < 6; ++i) {
		std::wstring k = L"Software\\Classes\\CLSID\\" + OxzGuid(*ids[i]) + L"\\InprocServer32";
		OxzSetSz(HKEY_LOCAL_MACHINE, k.c_str(), NULL, dll);
		OxzSetSz(HKEY_LOCAL_MACHINE, k.c_str(), L"ThreadingModel", L"Apartment");
	}
	OxzWriteOpenWith(exe);
	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
}

bool OxzIsInstalled()
{
	if (GetFileAttributesW((OxzProgramDir() + L"\\OxzGui.exe").c_str()) == INVALID_FILE_ATTRIBUTES)
		return false;
	wchar_t buf[80];
	DWORD cb = sizeof(buf);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\OxzArchive\\shellex\\DropHandler", NULL, RRF_RT_REG_SZ, NULL, buf, &cb) != ERROR_SUCCESS)
		return false;
	return _wcsicmp(buf, OxzGuid(CLSID_OxzDrop).c_str()) == 0;
}

bool OxzInstallHere(std::wstring& err)
{
	std::wstring dest = OxzProgramDir();
	std::wstring srcExe = OxzBeside(L"OxzGui.exe");
	std::wstring srcDll = OxzBeside(L"OxzShell.dll");
	CreateDirectoryW(dest.c_str(), NULL);
	if (GetFileAttributesW(srcDll.c_str()) == INVALID_FILE_ATTRIBUTES) {
		err = OxzTxt(OS_MISSING);
		return false;
	}
	if (!OxzCopyReplace(srcExe, dest + L"\\OxzGui.exe") || !OxzCopyReplace(srcDll, dest + L"\\OxzShell.dll")) {
		err = OxzTxt(OS_INSTALL_FAIL);
		return false;
	}
	{
		std::wstring srcSfx = OxzBeside(L"OxzSfx.exe");
		if (GetFileAttributesW(srcSfx.c_str()) != INVALID_FILE_ATTRIBUTES)
			OxzCopyReplace(srcSfx, dest + L"\\OxzSfx.exe");
	}
	OxzWriteVerbs(dest + L"\\OxzGui.exe");
	if (!OxzIsInstalled()) {
		err = OxzTxt(OS_INSTALL_FAIL);
		return false;
	}
	return true;
}

static void OxzDeleteKey(const wchar_t* key)
{
	RegDeleteTreeW(HKEY_LOCAL_MACHINE, key);
}

bool OxzRemoveInstall(std::wstring& err)
{
	OxzClearOpenWith(OxzProgramDir() + L"\\OxzGui.exe");
	OxzDeleteKey(L"Software\\Classes\\.oxz");
	OxzDeleteKey(L"Software\\Classes\\OxzArchive");
	OxzDeleteKey(L"Software\\Classes\\AllFilesystemObjects\\shell\\OxzPack");
	for (int i = 0; kOxzExtractExts[i]; ++i) {
		if (_wcsicmp(kOxzExtractExts[i], L".oxz") == 0) continue;
		std::wstring assoc = std::wstring(L"Software\\Classes\\SystemFileAssociations\\") + kOxzExtractExts[i] + L"\\shell\\Oxz";
		OxzDeleteKey(assoc.c_str());
	}
	OxzDeleteKey(L"Software\\Classes\\AllFilesystemObjects\\shell\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\AllFilesystemObjects\\shellex\\ContextMenuHandlers\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\Directory\\Background\\shell\\OxzPack");
	OxzDeleteKey(L"Software\\Classes\\Directory\\Background\\shell\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\Directory\\Background\\shellex\\ContextMenuHandlers\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\Directory\\shellex\\DragDropHandlers\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\Drive\\shellex\\DragDropHandlers\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\Folder\\shellex\\DragDropHandlers\\Oxz");
	OxzDeleteKey(L"Software\\Classes\\OxzArchive\\shell\\OxzExtractHere");
	OxzDeleteKey(L"Software\\Classes\\OxzArchive\\shell\\OxzExtractTo");
	OxzDeleteKey(L"Software\\Classes\\OxzArchive\\shell\\Oxz");
	const wchar_t* store[] = {
		L"OxzGui.Open", L"OxzGui.ExtractDlg", L"OxzGui.Here", L"OxzGui.To", L"OxzGui.Test",
		L"OxzGui.SepConv", L"OxzGui.ToOxz", L"OxzGui.ToZip", L"OxzGui.ToTar", L"OxzGui.To7z", L"OxzGui.ToLzh",
		L"OxzGui.Sep", L"OxzGui.CompressDlg", L"OxzGui.Compress", L"OxzGui.PackEach", L"OxzGui.CompressDlgDir", L"OxzGui.CompressDir"
	};
	for (int i = 0; i < 17; ++i) {
		std::wstring k = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CommandStore\\shell\\") + store[i];
		OxzDeleteKey(k.c_str());
	}
	OxzDeleteKey((L"Software\\Classes\\CLSID\\" + OxzGuid(CLSID_OxzPack)).c_str());
	OxzDeleteKey((L"Software\\Classes\\CLSID\\" + OxzGuid(CLSID_OxzHere)).c_str());
	OxzDeleteKey((L"Software\\Classes\\CLSID\\" + OxzGuid(CLSID_OxzTo)).c_str());
	OxzDeleteKey((L"Software\\Classes\\CLSID\\" + OxzGuid(CLSID_OxzDrop)).c_str());
	OxzDeleteKey((L"Software\\Classes\\CLSID\\" + OxzGuid(CLSID_OxzMenu)).c_str());
	OxzDeleteKey((L"Software\\Classes\\CLSID\\" + OxzGuid(CLSID_OxzDrag)).c_str());
	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
	std::wstring dir = OxzProgramDir();
	wchar_t self[32768];
	GetModuleFileNameW(NULL, self, 32768);
	if (OxzSamePath(OxzParent(self), dir)) {
		wchar_t temp[MAX_PATH];
		GetTempPathW(MAX_PATH, temp);
		std::wstring wipe = std::wstring(temp) + L"OxzGui_wipe.exe";
		CopyFileW(self, wipe.c_str(), FALSE);
		std::wstring cmd = OxzQuote(wipe) + L" /uninstall_wipe " + OxzQuote(dir);
		std::vector<wchar_t> buf(cmd.begin(), cmd.end());
		buf.push_back(0);
		STARTUPINFOW si;
		PROCESS_INFORMATION pi;
		memset(&si, 0, sizeof(si));
		memset(&pi, 0, sizeof(pi));
		si.cb = sizeof(si);
		if (CreateProcessW(NULL, &buf[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
			CloseHandle(pi.hThread);
			CloseHandle(pi.hProcess);
			ExitProcess(0);
		}
	} else {
		OxzRmTree(dir);
	}
	err.clear();
	return true;
}

bool OxzRelaunchElevated(const wchar_t* args)
{
	wchar_t exe[32768];
	SHELLEXECUTEINFOW si;
	GetModuleFileNameW(NULL, exe, 32768);
	memset(&si, 0, sizeof(si));
	si.cbSize = sizeof(si);
	si.fMask = SEE_MASK_NOCLOSEPROCESS;
	si.lpVerb = L"runas";
	si.lpFile = exe;
	si.lpParameters = args;
	si.nShow = SW_SHOWNORMAL;
	if (!ShellExecuteExW(&si)) return false;
	if (si.hProcess) {
		WaitForSingleObject(si.hProcess, INFINITE);
		CloseHandle(si.hProcess);
	}
	return true;
}

void OxzRefreshMenuText()
{
	if (!OxzIsInstalled()) return;
	OxzWriteVerbs(OxzProgramDir() + L"\\OxzGui.exe");
}
