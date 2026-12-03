// ogg.exe（x64）と KpiHost32（x86、Vst3Host_k32.cpp 経由）が同じソース。
// KpiHost32 配下にコピーを置くと、片方にしか修正が入らない。
#include "stdafx.h"
#include "Vst3Host.h"

#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "pluginterfaces/gui/iplugview.h"

#include <new>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

extern "C" int VstLiveShouldAbortProcess(void);

struct Vst3Inst;

namespace Vst3Detail {

using namespace Steinberg;
using namespace Steinberg::Vst;

enum { VST3_MAX_EVENTS = 2048, VST3_MAX_BUSES = 64, VST3_BLOCK = 512, VST3_SLICE = 64 };
// Groove Agent のように出力バスが多数あるドラム／マルチアウトは、
// マスター以外に声が乗るので、全バスをミックスへ足す。
enum { VST3_MAX_MIX_BUSES = 32 };

static wchar_t g_vst3Fail[256];

static void Vst3Fail(const wchar_t* why)
{
	g_vst3Fail[0] = 0;
	if (why) wcsncpy_s(g_vst3Fail, why, _TRUNCATE);
}

static int IidEqual(const TUID a, const TUID b)
{
	return memcmp(a, b, sizeof(TUID)) == 0;
}


// 本物の attribute list。2 コンポーネント構成のプラグインはホスト経由で会話する。
// スタブだとプログラム状態が落ち、無音のままになる。
class AttrList : public IAttributeList {
public:
	enum { MAX_ATTRS = 64, MAX_STR = 256 };
	explicit AttrList(bool heapOwned = false)
		: refs(1), count(0), owned(heapOwned ? 1 : 0)
	{
		ZeroMemory(items, sizeof(items));
	}
	~AttrList()
	{
		for (int i = 0; i < count; ++i) if (items[i].bin) free(items[i].bin);
	}
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IAttributeList_iid)) {
			*obj = static_cast<IAttributeList*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release()
	{
		const LONG n = InterlockedDecrement(&refs);
		if (n == 0 && owned) delete this;
		return (uint32)n;
	}
	tresult PLUGIN_API setInt(AttrID id, int64 v)
	{
		Item* it = Find(id, true); if (!it) return kResultFalse;
		it->kind = KIND_INT; it->i = v; return kResultOk;
	}
	tresult PLUGIN_API getInt(AttrID id, int64& v)
	{
		Item* it = Find(id, false);
		if (!it || it->kind != KIND_INT) return kResultFalse;
		v = it->i; return kResultOk;
	}
	tresult PLUGIN_API setFloat(AttrID id, double v)
	{
		Item* it = Find(id, true); if (!it) return kResultFalse;
		it->kind = KIND_FLOAT; it->f = v; return kResultOk;
	}
	tresult PLUGIN_API getFloat(AttrID id, double& v)
	{
		Item* it = Find(id, false);
		if (!it || it->kind != KIND_FLOAT) return kResultFalse;
		v = it->f; return kResultOk;
	}
	tresult PLUGIN_API setString(AttrID id, const TChar* s)
	{
		Item* it = Find(id, true); if (!it || !s) return kResultFalse;
		it->kind = KIND_STR;
		int n = 0;
		while (s[n] && n < MAX_STR - 1) { it->str[n] = s[n]; ++n; }
		it->str[n] = 0;
		return kResultOk;
	}
	tresult PLUGIN_API getString(AttrID id, TChar* out, uint32 bytes)
	{
		Item* it = Find(id, false);
		if (!it || it->kind != KIND_STR || !out) return kResultFalse;
		const uint32 room = bytes / sizeof(TChar);
		if (!room) return kResultFalse;
		uint32 n = 0;
		while (it->str[n] && n + 1 < room) { out[n] = it->str[n]; ++n; }
		out[n] = 0;
		return kResultOk;
	}
	tresult PLUGIN_API setBinary(AttrID id, const void* data, uint32 bytes)
	{
		Item* it = Find(id, true);
		if (!it || (!data && bytes)) return kResultFalse;
		if (it->bin) { free(it->bin); it->bin = NULL; it->binBytes = 0; }
		if (bytes) {
			it->bin = malloc(bytes);
			if (!it->bin) return kOutOfMemory;
			memcpy(it->bin, data, bytes);
			it->binBytes = bytes;
		}
		it->kind = KIND_BIN;
		return kResultOk;
	}
	tresult PLUGIN_API getBinary(AttrID id, const void*& data, uint32& bytes)
	{
		Item* it = Find(id, false);
		if (!it || it->kind != KIND_BIN) return kResultFalse;
		data = it->bin; bytes = it->binBytes; return kResultOk;
	}
private:
	enum { KIND_NONE = 0, KIND_INT, KIND_FLOAT, KIND_STR, KIND_BIN };
	struct Item {
		char id[128];
		int kind;
		int64 i;
		double f;
		TChar str[MAX_STR];
		void* bin;
		uint32 binBytes;
	};
	Item* Find(AttrID id, bool create)
	{
		if (!id) return NULL;
		for (int i = 0; i < count; ++i)
			if (strcmp(items[i].id, id) == 0) return &items[i];
		if (!create || count >= MAX_ATTRS) return NULL;
		Item* it = &items[count];
		strncpy_s(it->id, id, _TRUNCATE);
		it->kind = KIND_NONE; it->bin = NULL; it->binBytes = 0;
		++count;
		return it;
	}
	volatile LONG refs;
	int count;
	int owned;
	Item items[MAX_ATTRS];
};

class HostMessage : public IMessage {
public:
	HostMessage() : refs(1) { id[0] = 0; }
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IMessage_iid)) {
			*obj = static_cast<IMessage*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release()
	{
		const LONG n = InterlockedDecrement(&refs);
		if (n == 0) delete this;
		return (uint32)n;
	}
	FIDString PLUGIN_API getMessageID() { return id; }
	void PLUGIN_API setMessageID(FIDString s)
	{
		id[0] = 0;
		if (s) strncpy_s(id, s, _TRUNCATE);
	}
	IAttributeList* PLUGIN_API getAttributes() { return &attrs; }
private:
	volatile LONG refs;
	char id[128];
	AttrList attrs;
};

class MemStream : public IBStream {
public:
	MemStream() : refs(1), data(NULL), size(0), cap(0), pos(0) {}
	~MemStream() { if (data) free(data); }
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IBStream_iid)) {
			*obj = static_cast<IBStream*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	tresult PLUGIN_API read(void* buffer, int32 numBytes, int32* numRead)
	{
		if (numRead) *numRead = 0;
		if (!buffer || numBytes < 0) return kInvalidArgument;
		int32 n = numBytes;
		if (pos + n > size) n = size - pos;
		if (n < 0) n = 0;
		if (n) memcpy(buffer, data + pos, (size_t)n);
		pos += n;
		if (numRead) *numRead = n;
		return kResultOk;
	}
	tresult PLUGIN_API write(void* buffer, int32 numBytes, int32* numWritten)
	{
		if (numWritten) *numWritten = 0;
		if (!buffer || numBytes < 0) return kInvalidArgument;
		if (pos + numBytes > cap) {
			int32 nc = cap ? cap * 2 : 4096;
			while (nc < pos + numBytes) nc *= 2;
			BYTE* nd = (BYTE*)realloc(data, (size_t)nc);
			if (!nd) return kOutOfMemory;
			data = nd; cap = nc;
		}
		memcpy(data + pos, buffer, (size_t)numBytes);
		pos += numBytes;
		if (pos > size) size = pos;
		if (numWritten) *numWritten = numBytes;
		return kResultOk;
	}
	tresult PLUGIN_API seek(int64 p, int32 mode, int64* result)
	{
		int64 np = pos;
		if (mode == kIBSeekSet) np = p;
		else if (mode == kIBSeekCur) np = pos + p;
		else if (mode == kIBSeekEnd) np = size + p;
		if (np < 0) np = 0;
		pos = (int32)np;
		if (result) *result = pos;
		return kResultOk;
	}
	tresult PLUGIN_API tell(int64* p)
	{
		if (!p) return kInvalidArgument;
		*p = pos;
		return kResultOk;
	}
	void rewind() { pos = 0; }
	const BYTE* bytes() const { return data; }
	int32 length() const { return size; }
	/* Adopt a copy of external bytes (for setState). */
	tresult assignCopy(const void* src, int32 len)
	{
		if (data) { free(data); data = NULL; }
		size = cap = pos = 0;
		if (!src || len <= 0) return kResultOk;
		data = (BYTE*)malloc((size_t)len);
		if (!data) return kOutOfMemory;
		memcpy(data, src, (size_t)len);
		size = cap = len;
		pos = 0;
		return kResultOk;
	}
	/* Steal buffer for caller (malloc ownership). */
	BYTE* steal(int32* outLen)
	{
		BYTE* p = data;
		if (outLen) *outLen = size;
		data = NULL; size = cap = pos = 0;
		return p;
	}
private:
	volatile LONG refs;
	BYTE* data;
	int32 size, cap, pos;
};

// Editor gestures must reach the processor through the host. A no-op here is
// why kit loads and mixer moves looked fine in the GUI but left the audio
// side empty (Groove Agent is the loudest example).
class CompHandler : public IComponentHandler, public IComponentHandler2,
	public IUnitHandler {
public:
	CompHandler() : refs(1), owner(NULL) {}
	void SetOwner(::Vst3Inst* v) { owner = v; }
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IComponentHandler_iid)) {
			*obj = static_cast<IComponentHandler*>(this);
			addRef();
			return kResultOk;
		}
		if (IidEqual(iid, IComponentHandler2_iid)) {
			*obj = static_cast<IComponentHandler2*>(this);
			addRef();
			return kResultOk;
		}
		if (IidEqual(iid, IUnitHandler_iid)) {
			*obj = static_cast<IUnitHandler*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	tresult PLUGIN_API beginEdit(ParamID) { return kResultOk; }
	tresult PLUGIN_API performEdit(ParamID id, ParamValue valueNormalized);
	tresult PLUGIN_API endEdit(ParamID) { return kResultOk; }
	tresult PLUGIN_API restartComponent(int32 flags);
	tresult PLUGIN_API setDirty(TBool) { return kResultOk; }
	tresult PLUGIN_API requestOpenEditor(FIDString) { return kResultFalse; }
	tresult PLUGIN_API startGroupEdit() { return kResultOk; }
	tresult PLUGIN_API finishGroupEdit() { return kResultOk; }
	tresult PLUGIN_API notifyUnitSelection(UnitID) { return kResultOk; }
	tresult PLUGIN_API notifyProgramListChange(ProgramListID, int32) { return kResultOk; }
private:
	volatile LONG refs;
	::Vst3Inst* owner;
};

// The plug-in asks for its window to be resized through this, which VST3
// editors do as soon as they switch page or scale.
class PlugFrame : public Steinberg::IPlugFrame {
public:
	PlugFrame() : refs(1), wnd(NULL) {}
	void SetWindow(HWND h) { wnd = h; }
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, Steinberg::IPlugFrame_iid)) {
			*obj = static_cast<Steinberg::IPlugFrame*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	tresult PLUGIN_API resizeView(Steinberg::IPlugView* view, Steinberg::ViewRect* r)
	{
		if (!r) return kInvalidArgument;
		if (wnd) {
			RECT wr = { 0, 0, r->right - r->left, r->bottom - r->top };
			AdjustWindowRect(&wr, (DWORD)GetWindowLongW(wnd, GWL_STYLE), FALSE);
			SetWindowPos(wnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
				SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		if (view) view->onSize(r);
		return kResultOk;
	}
private:
	volatile LONG refs;
	HWND wnd;
};

class HostApplication : public IHostApplication {
public:
	HostApplication() : refs(1) {}

	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IHostApplication_iid)) {
			*obj = static_cast<IHostApplication*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }

	tresult PLUGIN_API getName(String128 name)
	{
		if (!name) return kInvalidArgument;
		static const char text[] = "ogg VST3 Host";
		int i = 0;
		for (; text[i] && i < 127; ++i) name[i] = (char16)text[i];
		name[i] = 0;
		return kResultOk;
	}
	tresult PLUGIN_API createInstance(TUID cid, TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(cid, IMessage_iid) && IidEqual(iid, IMessage_iid)) {
			*obj = new HostMessage();
			return kResultOk;
		}
		if (IidEqual(cid, IAttributeList_iid) && IidEqual(iid, IAttributeList_iid)) {
			*obj = new AttrList(true);
			return kResultOk;
		}
		return kNoInterface;
	}

private:
	volatile LONG refs;
};

class FixedEventList : public IEventList {
public:
	FixedEventList() : refs(1), count(0) {}

	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IEventList_iid)) {
			*obj = static_cast<IEventList*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	int32 PLUGIN_API getEventCount() { return count; }
	tresult PLUGIN_API getEvent(int32 index, Event& e)
	{
		if (index < 0 || index >= count) return kInvalidArgument;
		e = events[index];
		return kResultOk;
	}
	tresult PLUGIN_API addEvent(Event& e)
	{
		if (count >= VST3_MAX_EVENTS) return kOutOfMemory;
		events[count++] = e;
		return kResultOk;
	}
	void clear() { count = 0; }

	Event events[VST3_MAX_EVENTS];
	int32 count;

private:
	volatile LONG refs;
};

class ParamQueue : public IParamValueQueue {
public:
	ParamQueue() : refs(1), id(0), n(0) {}
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IParamValueQueue_iid)) {
			*obj = static_cast<IParamValueQueue*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	ParamID PLUGIN_API getParameterId() { return id; }
	int32 PLUGIN_API getPointCount() { return n; }
	tresult PLUGIN_API getPoint(int32 index, int32& sampleOffset, ParamValue& value)
	{
		if (index < 0 || index >= n) return kInvalidArgument;
		sampleOffset = off[index];
		value = val[index];
		return kResultOk;
	}
	tresult PLUGIN_API addPoint(int32 sampleOffset, ParamValue value, int32& index)
	{
		if (n >= 8) return kOutOfMemory;
		off[n] = sampleOffset;
		val[n] = value;
		index = n++;
		return kResultOk;
	}
	void reset(ParamID pid) { id = pid; n = 0; }

	ParamID id;
	int32 n;
	int32 off[8];
	ParamValue val[8];
private:
	volatile LONG refs;
};

class HostParamChanges : public IParameterChanges {
public:
	enum { MAX_QUEUES = 64 };
	HostParamChanges() : refs(1), nq(0) {}
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IParameterChanges_iid)) {
			*obj = static_cast<IParameterChanges*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	int32 PLUGIN_API getParameterCount() { return nq; }
	IParamValueQueue* PLUGIN_API getParameterData(int32 index)
	{
		if (index < 0 || index >= nq) return NULL;
		return &q[index];
	}
	IParamValueQueue* PLUGIN_API addParameterData(const ParamID& id, int32& index)
	{
		for (int32 i = 0; i < nq; ++i) if (q[i].id == id) { index = i; return &q[i]; }
		if (nq >= MAX_QUEUES) { index = -1; return NULL; }
		index = nq;
		q[nq].reset(id);
		return &q[nq++];
	}
	void clear() { nq = 0; }

	ParamQueue q[MAX_QUEUES];
	int32 nq;
private:
	volatile LONG refs;
};

class EmptyParameterChanges : public IParameterChanges {
public:
	EmptyParameterChanges() : refs(1) {}
	tresult PLUGIN_API queryInterface(const TUID iid, void** obj)
	{
		if (!obj) return kInvalidArgument;
		*obj = NULL;
		if (IidEqual(iid, FUnknown_iid) || IidEqual(iid, IParameterChanges_iid)) {
			*obj = static_cast<IParameterChanges*>(this);
			addRef();
			return kResultOk;
		}
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef() { return (uint32)InterlockedIncrement(&refs); }
	uint32 PLUGIN_API release() { return (uint32)InterlockedDecrement(&refs); }
	int32 PLUGIN_API getParameterCount() { return 0; }
	IParamValueQueue* PLUGIN_API getParameterData(int32) { return NULL; }
	IParamValueQueue* PLUGIN_API addParameterData(const ParamID&, int32& index)
	{
		index = -1;
		return NULL;
	}
private:
	volatile LONG refs;
};

static int IsDirectory(const wchar_t* path)
{
	const DWORD a = GetFileAttributesW(path);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int ResolveModulePath(const wchar_t* source, wchar_t* dll, int chars)
{
	if (!source || !*source || !dll || chars <= 0) return 0;
	dll[0] = 0;
	if (!IsDirectory(source)) {
		wcsncpy_s(dll, chars, source, _TRUNCATE);
		return GetFileAttributesW(dll) != INVALID_FILE_ATTRIBUTES;
	}
#ifdef _WIN64
	const wchar_t* platform = L"Contents\\x86_64-win\\*.vst3";
#else
	const wchar_t* platform = L"Contents\\x86-win\\*.vst3";
#endif
	wchar_t pattern[1024] = {};
	wcsncpy_s(pattern, source, _TRUNCATE);
	const size_t n = wcslen(pattern);
	if (n && pattern[n - 1] != L'\\') wcscat_s(pattern, L"\\");
	wcscat_s(pattern, platform);
	WIN32_FIND_DATAW fd = {};
	HANDLE find = FindFirstFileW(pattern, &fd);
	if (find == INVALID_HANDLE_VALUE) return 0;
	FindClose(find);
	wcsncpy_s(dll, chars, pattern, _TRUNCATE);
	wchar_t* slash = wcsrchr(dll, L'\\');
	if (!slash) return 0;
	wcscpy_s(slash + 1, chars - (int)(slash + 1 - dll), fd.cFileName);
	return 1;
}

typedef IPluginFactory* (PLUGIN_API *GetFactoryProc)();
typedef bool (PLUGIN_API *InitDllProc)();
typedef bool (PLUGIN_API *ExitDllProc)();

// Makes the plug-in's own folder both the current directory and a DLL search
// location for as long as it is being loaded, then puts everything back. RAII
// because Vst3Open bails out from a dozen places.
class ScopedPluginDir {
public:
	explicit ScopedPluginDir(const wchar_t* modulePath) : cookie(0)
	{
		prevCwd[0] = 0;
		dir[0] = 0;
		if (!modulePath) return;
		wcsncpy_s(dir, modulePath, _TRUNCATE);
		wchar_t* slash = wcsrchr(dir, L'\\');
		if (!slash) { dir[0] = 0; return; }
		*slash = 0;
		GetCurrentDirectoryW(_countof(prevCwd), prevCwd);
		SetCurrentDirectoryW(dir);
		cookie = AddDllDirectory(dir);
	}
	~ScopedPluginDir()
	{
		if (prevCwd[0]) SetCurrentDirectoryW(prevCwd);
		if (cookie) RemoveDllDirectory(cookie);
	}
private:
	ScopedPluginDir(const ScopedPluginDir&);
	ScopedPluginDir& operator=(const ScopedPluginDir&);
	wchar_t dir[1024];
	wchar_t prevCwd[MAX_PATH];
	DLL_DIRECTORY_COOKIE cookie;
};

} // namespace Vst3Detail

struct Vst3Inst {
	HMODULE module;
	Steinberg::IPluginFactory* factory;
	Steinberg::Vst::IComponent* component;       // プロセッサ側
	Steinberg::Vst::IAudioProcessor* processor;
	Steinberg::Vst::IEditController* controller; // GUI／プログラム。UI スレッド所有
	Steinberg::Vst::IMidiMapping* midiMap;
	Steinberg::Vst::IUnitInfo* units;
	Steinberg::Vst::ParamID progParam;           // プログラム変更パラメータ。無ければ 0
	Steinberg::Vst::ProgramListID progListId;
	int progCount;
	int hasProgParam;
	int midiInCh;          // MIDI 入力チャンネル数
	int instrumentClass;   // 1 = VST3 subcategory に Instrument
	int sawFactory2;
	Vst3Detail::HostApplication host;
	Vst3Detail::CompHandler handler;
	Vst3Detail::PlugFrame frame;
	Steinberg::IPlugView* view;                  // エディタ。無ければ NULL
	Vst3Detail::FixedEventList pending;          // 次ブロック以降へ持ち越す MIDI
	Vst3Detail::FixedEventList blockEvents;      // 今スライスに載せる分
	Vst3Detail::HostParamChanges params;
	Vst3Detail::EmptyParameterChanges outParams;
	Steinberg::Vst::ProcessContext ctx;
	int ok;
	int outputChannels;
	int bus0Channels;
	int audioIns;
	int audioOuts;
	int mixOutBuses;
	int initialized;
	int ctrlInit;
	int connected;
	int active;
	int processing;
	__int64 samplePos;
	float* extraBufs; // (mixOutBuses-1) x 2 x VST3_BLOCK。マスターへ加算
	CRITICAL_SECTION paramCs; // コントローラからの performEdit と Process の交差
	int paramCsReady;
	enum { SX_STORE = 65536 };
	BYTE sxStore[SX_STORE]; // SysEx をイベントが参照するあいだ保持
	int sxUsed;

	Vst3Inst()
		: module(NULL), factory(NULL), component(NULL), processor(NULL),
		  controller(NULL), midiMap(NULL), units(NULL),
		  progParam(0), progListId(-1), progCount(0), hasProgParam(0), midiInCh(1),
		  instrumentClass(0), sawFactory2(0),
		  view(NULL), ok(0), outputChannels(2), bus0Channels(2), audioIns(0), audioOuts(0), mixOutBuses(1),
		  initialized(0), ctrlInit(0),
		  connected(0), active(0), processing(0), samplePos(0), extraBufs(NULL),
		  paramCsReady(0), sxUsed(0)
	{
		ZeroMemory(&ctx, sizeof(ctx));
		InitializeCriticalSection(&paramCs);
		paramCsReady = 1;
		handler.SetOwner(this);
	}
	~Vst3Inst()
	{
		if (paramCsReady) { DeleteCriticalSection(&paramCs); paramCsReady = 0; }
	}
};

namespace Vst3Detail {
// Push every controller parameter value into the processor's input parameter
// queue for the next process(). The host editor triggers this via
// restartComponent(kParamValuesChanged); the song path (mid/mp*) has no editor,
// so after a state restore the processor keeps running at default values and
// instruments whose live kit lives on the controller side (Groove Agent,
// HALion, …) come out silent. Calling this after setState mirrors the editor.
void PushControllerParams(Vst3Inst* owner)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!owner || !owner->ok || !owner->controller) return;
	EnterCriticalSection(&owner->paramCs);
	const int32 np = owner->controller->getParameterCount();
	for (int32 i = 0; i < np && i < 512; ++i) {
		ParameterInfo pi = {};
		if (owner->controller->getParameterInfo(i, pi) != kResultOk) continue;
		int32 index = 0;
		IParamValueQueue* q = owner->params.addParameterData(pi.id, index);
		if (!q) break;
		int32 pt = 0;
		q->addPoint(0, owner->controller->getParamNormalized(pi.id), pt);
	}
	LeaveCriticalSection(&owner->paramCs);
}
} // namespace Vst3Detail

Steinberg::tresult PLUGIN_API Vst3Detail::CompHandler::performEdit(
	Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue valueNormalized)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!owner || !owner->ok) return kResultFalse;
	EnterCriticalSection(&owner->paramCs);
	int32 index = 0;
	IParamValueQueue* q = owner->params.addParameterData(id, index);
	if (q) {
		int32 pi = 0;
		q->addPoint(0, valueNormalized, pi);
	}
	LeaveCriticalSection(&owner->paramCs);
	return kResultOk;
}

Steinberg::tresult PLUGIN_API Vst3Detail::CompHandler::restartComponent(int32 flags)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!owner || !owner->ok) return kResultFalse;
	// Editor-driven kit/preset loads change many parameters at once. Push the
	// current controller values into the next process() so the processor side
	// matches what the GUI is showing.
	if ((flags & kParamValuesChanged) && owner->controller)
		Vst3Detail::PushControllerParams(owner);
	if (flags & (kLatencyChanged | kIoChanged)) {
		if (owner->processor && owner->processing) {
			owner->processor->setProcessing(false);
			owner->processing = 0;
		}
		if (owner->component && owner->active) {
			owner->component->setActive(false);
			owner->active = 0;
		}
		if (owner->component && owner->component->setActive(true) == kResultOk)
			owner->active = 1;
		if (owner->processor && owner->processor->setProcessing(true) == kResultOk)
			owner->processing = 1;
	}
	return kResultOk;
}

Vst3Inst* Vst3Open(const wchar_t* vst3PathOrDll)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	wchar_t modulePath[1024] = {};
	if (!ResolveModulePath(vst3PathOrDll, modulePath, 1024)) return NULL;

	// Instruments that pull sample content or a companion DLL by relative path
	// during initialize() find nothing when the current directory belongs to
	// the host, and then play silence without reporting an error.
	ScopedPluginDir plugDir(modulePath);

	Vst3Inst* v = new (std::nothrow) Vst3Inst;
	if (!v) return NULL;
	v->module = LoadLibraryW(modulePath);
	if (!v->module) { Vst3Fail(L"LoadLibrary"); Vst3Close(v); return NULL; }

	InitDllProc initDll = (InitDllProc)GetProcAddress(v->module, "InitDll");
	if (initDll && !initDll()) { Vst3Fail(L"InitDll"); Vst3Close(v); return NULL; }

	GetFactoryProc getFactory =
		(GetFactoryProc)GetProcAddress(v->module, "GetPluginFactory");
	if (!getFactory) { Vst3Fail(L"GetPluginFactory"); Vst3Close(v); return NULL; }
	v->factory = getFactory();
	if (!v->factory) { Vst3Fail(L"factory null"); Vst3Close(v); return NULL; }
	IPluginFactory3* factory3 = NULL;
	if (v->factory->queryInterface(IPluginFactory3_iid,
		(void**)&factory3) == kResultOk && factory3) {
		factory3->setHostContext(&v->host);
		factory3->release();
	}

	TUID selected = {};
	int haveClass = 0;
	int haveInstrument = 0;
	IPluginFactory2* factory2 = NULL;
	if (v->factory->queryInterface(IPluginFactory2_iid,
		(void**)&factory2) == kResultOk && factory2) {
		v->sawFactory2 = 1;
		for (int32 i = 0; i < v->factory->countClasses(); ++i) {
			PClassInfo2 ci;
			if (factory2->getClassInfo2(i, &ci) != kResultOk ||
				strcmp(ci.category, kVstAudioEffectClass) != 0) continue;
			const int instrument = strstr(ci.subCategories, "Instrument") != NULL;
			if (!haveClass || (instrument && !haveInstrument)) {
				memcpy(selected, ci.cid, sizeof(TUID));
				haveClass = 1;
				haveInstrument = instrument;
			}
		}
		factory2->release();
	} else {
		for (int32 i = 0; i < v->factory->countClasses(); ++i) {
			PClassInfo ci;
			if (v->factory->getClassInfo(i, &ci) == kResultOk &&
				strcmp(ci.category, kVstAudioEffectClass) == 0) {
				memcpy(selected, ci.cid, sizeof(TUID));
				haveClass = 1;
				break;
			}
		}
	}
	if (!haveClass) { Vst3Fail(L"no audio class"); Vst3Close(v); return NULL; }
	v->instrumentClass = haveInstrument;

	if (v->factory->createInstance(selected, IComponent_iid,
		(void**)&v->component) != kResultOk || !v->component) {
		Vst3Fail(L"createComponent"); Vst3Close(v); return NULL;
	}
	if (v->component->queryInterface(IAudioProcessor_iid,
		(void**)&v->processor) != kResultOk || !v->processor) {
		Vst3Fail(L"no IAudioProcessor"); Vst3Close(v); return NULL;
	}
	// kSimple は音源の入出力を 1:1 に畳む。TONEX などアンプ FX は非対応で、
	// 呼ぶとバス状態が壊れてスキャン中に落ちる。音源だけに限る。
	if (haveInstrument)
		v->component->setIoMode(kSimple);
	if (v->component->initialize(&v->host) != kResultOk) {
		Vst3Fail(L"initialize"); Vst3Close(v); return NULL;
	}
	v->initialized = 1;

	// Steinberg synths keep default patch on the edit controller. Without
	// connecting it, oscillators/volume stay at 0 and MIDI probe is silent.
	if (v->component->queryInterface(IEditController_iid,
		(void**)&v->controller) == kResultOk && v->controller) {
		v->controller->setComponentHandler(&v->handler);
	} else {
		v->controller = NULL;
		TUID ctrlCid = {};
		if (v->component->getControllerClassId(ctrlCid) == kResultOk) {
			v->factory->createInstance(ctrlCid, IEditController_iid,
				(void**)&v->controller);
		}
		if (v->controller) {
			if (v->controller->initialize(&v->host) == kResultOk)
				v->ctrlInit = 1;
			v->controller->setComponentHandler(&v->handler);
			Steinberg::Vst::IConnectionPoint* cpComp = NULL;
			Steinberg::Vst::IConnectionPoint* cpCtrl = NULL;
			v->component->queryInterface(Steinberg::Vst::IConnectionPoint_iid, (void**)&cpComp);
			v->controller->queryInterface(Steinberg::Vst::IConnectionPoint_iid, (void**)&cpCtrl);
			if (cpComp && cpCtrl && cpComp != cpCtrl) {
				cpComp->connect(cpCtrl);
				cpCtrl->connect(cpComp);
				v->connected = 1;
			}
			if (cpComp) cpComp->release();
			if (cpCtrl) cpCtrl->release();
			MemStream st;
			if (v->component->getState(&st) == kResultOk) {
				st.rewind();
				v->controller->setComponentState(&st);
			}
		}
	}

	int32 audioIns = v->component->getBusCount(kAudio, kInput);
	int32 audioOuts = v->component->getBusCount(kAudio, kOutput);
	if (audioOuts < 1) {
		Vst3Fail(L"no audio out bus"); Vst3Close(v); return NULL;
	}
	/* kSimple: one stereo in (if the plug has any) and one stereo out.
	   Asking Groove Agent for 32 pad buses made process() too heavy for the
	   song buffer (underrun) and left the kit silent. */
	SpeakerArrangement inArr = SpeakerArr::kStereo;
	SpeakerArrangement outArr = SpeakerArr::kStereo;
	int useIn = (audioIns > 0) ? 1 : 0;
	if (haveInstrument) {
		v->processor->setBusArrangements(useIn ? &inArr : NULL, useIn, &outArr, 1);
	} else {
		// エフェクトは宣言バス全部の配置を渡す。1本だけ渡すとサイドチェイン持ち
		// （TONEX 等）が setBusArrangements 内で落ちる。
		SpeakerArrangement inA[8];
		SpeakerArrangement outA[8];
		int nIn = (int)audioIns;
		int nOut = (int)audioOuts;
		if (nIn > 8) nIn = 8;
		if (nIn < 0) nIn = 0;
		if (nOut > 8) nOut = 8;
		if (nOut < 1) nOut = 1;
		for (int i = 0; i < nIn; ++i) {
			BusInfo bi = {};
			int ch = 2;
			if (v->component->getBusInfo(kAudio, kInput, i, bi) == kResultOk && bi.channelCount == 1)
				ch = 1;
			inA[i] = (ch == 1) ? SpeakerArr::kMono : SpeakerArr::kStereo;
		}
		for (int i = 0; i < nOut; ++i) {
			BusInfo bi = {};
			int ch = 2;
			if (v->component->getBusInfo(kAudio, kOutput, i, bi) == kResultOk && bi.channelCount == 1)
				ch = 1;
			outA[i] = (ch == 1) ? SpeakerArr::kMono : SpeakerArr::kStereo;
		}
		if (v->processor->setBusArrangements(nIn ? inA : NULL, nIn, outA, nOut) != kResultOk)
			v->processor->setBusArrangements(useIn ? &inArr : NULL, useIn, &outArr, 1);
		audioIns = v->component->getBusCount(kAudio, kInput);
		audioOuts = v->component->getBusCount(kAudio, kOutput);
		useIn = (audioIns > 0) ? 1 : 0;
	}

	BusInfo outInfo = {};
	if (v->component->getBusInfo(kAudio, kOutput, 0, outInfo) != kResultOk) {
		Vst3Fail(L"getBusInfo out0"); Vst3Close(v); return NULL;
	}
	if (outInfo.channelCount < 1) {
		Vst3Fail(L"out0 has 0 ch"); Vst3Close(v); return NULL;
	}
	v->bus0Channels = outInfo.channelCount;
	if (v->bus0Channels > 16) v->bus0Channels = 16;
	v->outputChannels = (v->bus0Channels >= 2) ? 2 : 1;
	v->audioIns = useIn;
	v->audioOuts = 1;
	v->mixOutBuses = 1;

	ProcessSetup setup = {};
	setup.processMode = kRealtime;
	setup.symbolicSampleSize = kSample32;
	setup.maxSamplesPerBlock = VST3_BLOCK;
	setup.sampleRate = 44100.0;
	if (v->processor->canProcessSampleSize(kSample32) != kResultTrue ||
		v->processor->setupProcessing(setup) != kResultOk) {
		Vst3Fail(L"setupProcessing"); Vst3Close(v); return NULL;
	}
	for (int32 i = 0; i < v->component->getBusCount(kEvent, kInput); ++i)
		v->component->activateBus(kEvent, kInput, i, true);
	// Groove Agent declares a stereo audio input (sidechain / pad). Leaving it
	// inactive made process() run with a mismatched bus layout and stay silent.
	for (int32 i = 0; i < audioIns; ++i)
		v->component->activateBus(kAudio, kInput, i, i == 0 && useIn);
	for (int32 i = 0; i < audioOuts; ++i)
		v->component->activateBus(kAudio, kOutput, i, i == 0);
	if (v->component->setActive(true) != kResultOk) {
		Vst3Fail(L"setActive"); Vst3Close(v); return NULL;
	}
	v->active = 1;
	if (v->processor->setProcessing(true) != kResultOk) {
		Vst3Fail(L"setProcessing"); Vst3Close(v); return NULL;
	}
	v->processing = 1;
	if (v->controller)
		v->controller->queryInterface(IMidiMapping_iid, (void**)&v->midiMap);
	v->midiInCh = 1;
	{
		BusInfo ev = {};
		if (v->component->getBusInfo(kEvent, kInput, 0, ev) == kResultOk &&
			ev.channelCount > 0)
			v->midiInCh = ev.channelCount;
	}
	if (v->controller) {
		v->controller->queryInterface(IUnitInfo_iid, (void**)&v->units);
		if (v->units) {
			const int32 nlist = v->units->getProgramListCount();
			for (int32 li = 0; li < nlist; ++li) {
				ProgramListInfo pli = {};
				if (v->units->getProgramListInfo(li, pli) != kResultOk) continue;
				if (pli.programCount > v->progCount) {
					v->progCount = pli.programCount;
					v->progListId = pli.id;
				}
			}
		}
		const int32 np = v->controller->getParameterCount();
		for (int32 i = 0; i < np; ++i) {
			ParameterInfo pi = {};
			if (v->controller->getParameterInfo(i, pi) != kResultOk) continue;
			if (pi.flags & ParameterInfo::kIsProgramChange) {
				v->progParam = pi.id;
				v->hasProgParam = 1;
				const int pc = (pi.stepCount > 0) ? (pi.stepCount + 1) : 0;
				if (pc > v->progCount) v->progCount = pc;
				break;
			}
		}
	}
	v->ok = 1;
	Vst3Fail(L"");
	return v;
}

void Vst3Close(Vst3Inst* v)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!v) return;
	v->ok = 0;
	Vst3EditorClose(v);
	if (v->processor && v->processing) {
		v->processor->setProcessing(false);
		v->processing = 0;
	}
	if (v->component && v->active) {
		v->component->setActive(false);
		v->active = 0;
	}
	if (v->connected && v->component && v->controller) {
		Steinberg::Vst::IConnectionPoint* cpComp = NULL;
		Steinberg::Vst::IConnectionPoint* cpCtrl = NULL;
		v->component->queryInterface(Steinberg::Vst::IConnectionPoint_iid, (void**)&cpComp);
		v->controller->queryInterface(Steinberg::Vst::IConnectionPoint_iid, (void**)&cpCtrl);
		if (cpComp && cpCtrl) {
			cpComp->disconnect(cpCtrl);
			cpCtrl->disconnect(cpComp);
		}
		if (cpComp) cpComp->release();
		if (cpCtrl) cpCtrl->release();
		v->connected = 0;
	}
	if (v->controller && v->ctrlInit) {
		v->controller->terminate();
		v->ctrlInit = 0;
	}
	if (v->component && v->initialized) {
		v->component->terminate();
		v->initialized = 0;
	}
	if (v->units) { v->units->release(); v->units = NULL; }
	if (v->midiMap) { v->midiMap->release(); v->midiMap = NULL; }
	if (v->controller) { v->controller->release(); v->controller = NULL; }
	if (v->processor) { v->processor->release(); v->processor = NULL; }
	if (v->component) { v->component->release(); v->component = NULL; }
	if (v->factory) { v->factory->release(); v->factory = NULL; }
	if (v->module) {
		ExitDllProc exitDll = (ExitDllProc)GetProcAddress(v->module, "ExitDll");
		if (exitDll) exitDll();
		FreeLibrary(v->module);
		v->module = NULL;
	}
	if (v->extraBufs) { free(v->extraBufs); v->extraBufs = NULL; }
	delete v;
}

static void MapMidiCc(Vst3Inst* v, Steinberg::int16 channel,
	Steinberg::Vst::CtrlNumber cn, Steinberg::Vst::ParamValue val, int sampleOffset)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!v || !v->midiMap) return;
	ParamID id = 0;
	if (v->midiMap->getMidiControllerAssignment(0, channel, cn, id) != kResultOk)
		return;
	if (v->controller) v->controller->setParamNormalized(id, val);
	EnterCriticalSection(&v->paramCs);
	int32 qi = 0;
	IParamValueQueue* q = v->params.addParameterData(id, qi);
	if (q) {
		int32 pi = 0;
		q->addPoint(sampleOffset < 0 ? 0 : sampleOffset, val, pi);
	}
	LeaveCriticalSection(&v->paramCs);
}

void Vst3MidiShort(Vst3Inst* v, DWORD msg, int sampleOffset)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!v || !v->ok) return;
	Event e = {};
	e.busIndex = 0;
	e.sampleOffset = sampleOffset < 0 ? 0 : sampleOffset;
	e.flags = 0;
	const int status = msg & 0xff;
	const int type = status & 0xf0;
	int channel = status & 15;
	/* A dedicated kit (Groove Agent) often has 1 event channel, or 16 with
	   the instrument on ch0. SMF drum ch10 must still trigger the kit. */
	if (v->midiInCh <= 1)
		channel = 0;
	else if (channel >= v->midiInCh)
		channel = channel % v->midiInCh;
	const int d1 = (msg >> 8) & 0x7f;
	const int d2 = (msg >> 16) & 0x7f;
	if (type == 0xb0)
		MapMidiCc(v, (int16)channel, (CtrlNumber)d1, d2 / 127.0, e.sampleOffset);
	else if (type == 0xc0)
		MapMidiCc(v, (int16)channel, kCtrlProgramChange, d1 / 127.0, e.sampleOffset);
	else if (type == 0xd0)
		MapMidiCc(v, (int16)channel, kAfterTouch, d1 / 127.0, e.sampleOffset);
	else if (type == 0xe0)
		MapMidiCc(v, (int16)channel, kPitchBend,
			((d2 << 7) | d1) / 16383.0, e.sampleOffset);
	if (v->pending.count >= VST3_MAX_EVENTS) return;
	if (type == 0x90 && d2) {
		e.type = Event::kNoteOnEvent;
		e.noteOn.channel = (int16)channel;
		e.noteOn.pitch = (int16)d1;
		e.noteOn.tuning = 0;
		e.noteOn.velocity = d2 / 127.0f;
		e.noteOn.length = 0;
		// -1 means "no id", so the plug-in matches note-off by channel and
		// pitch. Using the pitch as an id collides between MIDI channels on a
		// multi-timbral instance, where a note-off then releases the wrong
		// voice and the original one keeps sounding.
		e.noteOn.noteId = -1;
	} else if (type == 0x80 || type == 0x90) {
		e.type = Event::kNoteOffEvent;
		e.noteOff.channel = (int16)channel;
		e.noteOff.pitch = (int16)d1;
		e.noteOff.velocity = (d2 ? d2 : 64) / 127.0f;
		e.noteOff.noteId = -1;
		e.noteOff.tuning = 0;
	} else if (type == 0xa0) {
		e.type = Event::kPolyPressureEvent;
		e.polyPressure.channel = (int16)channel;
		e.polyPressure.pitch = (int16)d1;
		e.polyPressure.pressure = d2 / 127.0f;
		e.polyPressure.noteId = -1;
	} else {
		e.type = Event::kLegacyMIDICCOutEvent;
		e.midiCCOut.channel = (int8)channel;
		e.midiCCOut.value2 = (int8)d2;
		if (type == 0xb0) {
			e.midiCCOut.controlNumber = (uint8)d1;
			e.midiCCOut.value = (int8)d2;
		} else if (type == 0xc0) {
			e.midiCCOut.controlNumber = (uint8)ControllerNumbers::kCtrlProgramChange;
			e.midiCCOut.value = (int8)d1;
		} else if (type == 0xd0) {
			e.midiCCOut.controlNumber = (uint8)ControllerNumbers::kAfterTouch;
			e.midiCCOut.value = (int8)d1;
		} else if (type == 0xe0) {
			e.midiCCOut.controlNumber = (uint8)ControllerNumbers::kPitchBend;
			e.midiCCOut.value = (int8)d1;
		} else {
			return;
		}
	}
	v->pending.addEvent(e);
}

void Vst3DrainUntilQuiet(Vst3Inst* v, int maxBlocks)
{
	if (!v || !v->ok || !v->processor || maxBlocks <= 0) return;
	float l[512], r[512];
	int quiet = 0;
	for (int b = 0; b < maxBlocks && quiet < 2; ++b) {
		if (VstLiveShouldAbortProcess()) return;
		Vst3Process(v, l, r, 512);
		float peak = 0.f;
		for (int i = 0; i < 512; ++i) {
			float a = l[i]; if (a < 0.f) a = -a; if (a > peak) peak = a;
			a = r[i]; if (a < 0.f) a = -a; if (a > peak) peak = a;
		}
		if (peak < 1.0e-4f) ++quiet;
		else quiet = 0;
	}
}

void Vst3ReleaseNotes(Vst3Inst* v)
{
	if (!v || !v->ok || !v->processor) return;
	if (VstLiveShouldAbortProcess()) return;
	int chs = v->midiInCh;
	if (chs <= 1) chs = 1;
	if (chs > 16) chs = 16;
	float l[512], r[512];
	for (int ch = 0; ch < chs; ++ch) {
		for (int n = 0; n < 128; ++n)
			Vst3MidiShort(v, (DWORD)((0x80 | ch) | (n << 8) | (64 << 16)), 0);
		if (VstLiveShouldAbortProcess()) return;
		Vst3Process(v, l, r, 512);
	}
	Vst3DrainUntilQuiet(v, 48);
}

void Vst3MidiSysex(Vst3Inst* v, const unsigned char* data, int bytes, int sampleOffset)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!v || !v->ok || !data || bytes < 2) return;
	if (v->pending.count >= (int32)(sizeof(v->pending.events) / sizeof(v->pending.events[0]))) return;
	if (bytes > Vst3Inst::SX_STORE) bytes = Vst3Inst::SX_STORE;
	/* 未処理イベントが指しているダンプを巻き戻して上書きしない。
	   開幕の GS DT1 を一塊で送ると 4KB で Reset 本体が壊れていた。 */
	if (v->sxUsed + bytes > Vst3Inst::SX_STORE) {
		if (v->pending.count == 0)
			v->sxUsed = 0;
		if (v->sxUsed + bytes > Vst3Inst::SX_STORE)
			return;
	}
	memcpy(v->sxStore + v->sxUsed, data, (size_t)bytes);
	Event e = {};
	e.busIndex = 0;
	e.sampleOffset = sampleOffset < 0 ? 0 : sampleOffset;
	e.type = Event::kDataEvent;
	e.data.size = (uint32)bytes;
	e.data.type = DataEvent::kMidiSysEx;
	e.data.bytes = v->sxStore + v->sxUsed;
	v->sxUsed += bytes;
	v->pending.addEvent(e);
}

int Vst3EditorOpen(Vst3Inst* v, void* parentHwnd, int* outW, int* outH)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!v || !v->ok || !v->controller || !parentHwnd) return -1;
	if (v->view) return 0;
	IPlugView* view = NULL;
	__try { view = v->controller->createView(ViewType::kEditor); }
	__except (EXCEPTION_EXECUTE_HANDLER) { view = NULL; }
	if (!view) { Vst3Fail(L"createView"); return -2; }
	tresult rc = kResultFalse;
	__try {
		if (view->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue) {
			v->frame.SetWindow((HWND)parentHwnd);
			view->setFrame(&v->frame);
			rc = view->attached(parentHwnd, kPlatformTypeHWND);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { rc = kResultFalse; }
	if (rc != kResultOk) {
		Vst3Fail(L"attached");
		__try { view->setFrame(NULL); view->release(); }
		__except (EXCEPTION_EXECUTE_HANDLER) {}
		return -3;
	}
	ViewRect r = {};
	__try {
		if (view->getSize(&r) != kResultOk) r.right = r.bottom = 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { r.right = r.bottom = 0; }
	if (outW) *outW = (r.right > r.left) ? (r.right - r.left) : 640;
	if (outH) *outH = (r.bottom > r.top) ? (r.bottom - r.top) : 480;
	v->view = view;
	return 0;
}

void Vst3EditorClose(Vst3Inst* v)
{
	Vst3EditorCloseEx(v, 0);
}

int Vst3EditorAttached(Vst3Inst* v)
{
	return (v && v->view) ? 1 : 0;
}

/* soft!=0: skip view->removed(). VST3 IPlugView (Steinberg FrameWindowClass,
   SampleTank, Groove Agent, …) can wait there forever. */
void Vst3EditorCloseEx(Vst3Inst* v, int soft)
{
	if (!v || !v->view) return;
	Steinberg::IPlugView* view = v->view;
	v->view = NULL;
	__try {
		if (!soft)
			view->removed();
		view->setFrame(NULL);
		view->release();
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {}
	v->frame.SetWindow(NULL);
}

// 64 サンプルずつ切って process。イベントは sampleOffset でこのスライスに載るものだけ渡す。
void Vst3Process(Vst3Inst* v, float* outL, float* outR, int frames)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!outL || !outR || frames <= 0) return;
	/* Pending events stay queued for the next real process(). */
	if (!v || !v->ok || !v->processor || VstLiveShouldAbortProcess()) {
		ZeroMemory(outL, frames * sizeof(float));
		ZeroMemory(outR, frames * sizeof(float));
		return;
	}
	int done = 0;
	while (done < frames) {
		int count = frames - done;
		if (count > VST3_SLICE) count = VST3_SLICE;
		ZeroMemory(outL + done, count * sizeof(float));
		ZeroMemory(outR + done, count * sizeof(float));

		v->blockEvents.clear();
		int keep = 0;
		for (int i = 0; i < v->pending.count; ++i) {
			Event e = v->pending.events[i];
			if (e.sampleOffset < count) {
				v->blockEvents.addEvent(e);
			} else {
				e.sampleOffset -= count;
				v->pending.events[keep++] = e;
			}
		}
		v->pending.count = keep;

		enum { VST3_MAX_IN_BUSES = 8 };
		__declspec(align(32)) float zin[VST3_MAX_IN_BUSES][2][VST3_BLOCK];
		ZeroMemory(zin, sizeof(zin));
		AudioBusBuffers inputs[VST3_MAX_IN_BUSES];
		ZeroMemory(inputs, sizeof(inputs));
		float* inPtr[VST3_MAX_IN_BUSES][2];
		int nIn = v->audioIns;
		if (nIn > VST3_MAX_IN_BUSES) nIn = VST3_MAX_IN_BUSES;
		if (nIn < 0) nIn = 0;
		for (int i = 0; i < nIn; ++i) {
			inPtr[i][0] = zin[i][0];
			inPtr[i][1] = zin[i][1];
			inputs[i].numChannels = 2;
			inputs[i].silenceFlags = 3;
			inputs[i].channelBuffers32 = inPtr[i];
		}

		__declspec(align(32)) float dump[16][VST3_BLOCK];
		ZeroMemory(dump, sizeof(dump));
		int nch = v->bus0Channels > 0 ? v->bus0Channels : 2;
		if (nch > 16) nch = 16;
		float* channels[16];
		channels[0] = outL + done;
		channels[1] = (nch >= 2) ? (outR + done) : dump[1];
		for (int c = 2; c < nch; ++c) channels[c] = dump[c];
		AudioBusBuffers output[VST3_MAX_MIX_BUSES];
		ZeroMemory(output, sizeof(output));
		output[0].numChannels = nch;
		output[0].silenceFlags = 0;
		output[0].channelBuffers32 = channels;
		float* extraCh[VST3_MAX_MIX_BUSES - 1][2];
		ZeroMemory(extraCh, sizeof(extraCh));
		const int nOut = (v->mixOutBuses > 1 && v->extraBufs) ? v->mixOutBuses : 1;
		if (nOut > 1)
			ZeroMemory(v->extraBufs,
				(size_t)(nOut - 1) * 2 * VST3_BLOCK * sizeof(float));
		for (int b = 1; b < nOut; ++b) {
			extraCh[b - 1][0] = v->extraBufs + (size_t)(b - 1) * 2 * VST3_BLOCK;
			extraCh[b - 1][1] = extraCh[b - 1][0] + VST3_BLOCK;
			output[b].numChannels = 2;
			output[b].silenceFlags = 3;
			output[b].channelBuffers32 = extraCh[b - 1];
		}

		v->ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid |
			ProcessContext::kTimeSigValid | ProcessContext::kContTimeValid;
		v->ctx.sampleRate = 44100.0;
		v->ctx.projectTimeSamples = v->samplePos;
		v->ctx.continousTimeSamples = v->samplePos;
		v->ctx.tempo = 120.0;
		v->ctx.timeSigNumerator = 4;
		v->ctx.timeSigDenominator = 4;

		ProcessData data = {};
		data.processMode = kRealtime;
		data.symbolicSampleSize = kSample32;
		data.numSamples = count;
		data.numInputs = nIn;
		data.numOutputs = nOut;
		data.inputs = nIn ? inputs : NULL;
		data.outputs = output;
		EnterCriticalSection(&v->paramCs);
		data.inputParameterChanges = &v->params;
		data.outputParameterChanges = &v->outParams;
		data.inputEvents = &v->blockEvents;
		data.processContext = &v->ctx;
		if (v->processor->process(data) != kResultOk) {
			/* kResultFalse is not a dead instance. Host AudioThread keeps
			   calling process(); song used to set ok=0 here and every later
			   block (including mid/mp*) came out silent. */
			ZeroMemory(outL + done, count * sizeof(float));
			ZeroMemory(outR + done, count * sizeof(float));
		}
		v->params.clear();
		LeaveCriticalSection(&v->paramCs);
		if (nch == 1)
			memcpy(outR + done, outL + done, count * sizeof(float));
		for (int i = 0; i < count; ++i) {
			float l = outL[done + i], r = outR[done + i];
			if (l != l || l > 8.f || l < -8.f) l = 0.f;
			if (r != r || r > 8.f || r < -8.f) r = 0.f;
			outL[done + i] = l;
			outR[done + i] = r;
		}
		v->samplePos += count;
		done += count;
	}
	if (v->pending.count == 0)
		v->sxUsed = 0;
}

int Vst3IsOk(Vst3Inst* v)
{
	return v && v->ok;
}

int Vst3GetLatencySamples(Vst3Inst* v)
{
	if (!v || !v->ok || !v->processor) return 0;
	const Steinberg::uint32 n = v->processor->getLatencySamples();
	if (n > 192000u * 2u) return 192000 * 2;
	return (int)n;
}

int Vst3MidiChannels(Vst3Inst* v)
{
	return v ? v->midiInCh : 0;
}

int Vst3IsInstrument(Vst3Inst* v)
{
	if (!v || !v->ok) return 0;
	if (v->instrumentClass) return 1;
	// No IPluginFactory2: subcategory is unknown, so MIDI in is the fallback.
	return (!v->sawFactory2 && v->midiInCh > 0) ? 1 : 0;
}

int Vst3ProgramCount(Vst3Inst* v)
{
	return v ? v->progCount : 0;
}

int Vst3ProgramName(Vst3Inst* v, int index, wchar_t* out, int outChars)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (out && outChars > 0) out[0] = 0;
	if (!v || !v->ok || index < 0 || !out || outChars <= 0) return 0;
	if (v->units && v->progListId != kNoProgramListId && index < v->progCount) {
		String128 name = {};
		if (v->units->getProgramName(v->progListId, index, name) == kResultOk) {
			int i = 0;
			for (; i < outChars - 1 && i < 128 && name[i]; ++i)
				out[i] = (wchar_t)name[i];
			out[i] = 0;
			return out[0] ? 1 : 0;
		}
	}
	_snwprintf_s(out, outChars, _TRUNCATE, L"Program %d", index);
	return 1;
}

int Vst3SetProgram(Vst3Inst* v, int index)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!v || !v->ok || index < 0) return 0;
	if (v->hasProgParam && v->controller) {
		const int den = (v->progCount > 1) ? (v->progCount - 1) : 1;
		ParamValue nv = (ParamValue)index / (ParamValue)den;
		if (nv < 0) nv = 0;
		if (nv > 1) nv = 1;
		IEditControllerHostEditing* hostEdit = NULL;
		v->controller->queryInterface(IEditControllerHostEditing_iid, (void**)&hostEdit);
		if (hostEdit) hostEdit->beginEditFromHost(v->progParam);
		v->controller->setParamNormalized(v->progParam, nv);
		if (hostEdit) {
			hostEdit->endEditFromHost(v->progParam);
			hostEdit->release();
		}
		int32 qi = 0;
		EnterCriticalSection(&v->paramCs);
		IParamValueQueue* q = v->params.addParameterData(v->progParam, qi);
		if (q) {
			int32 pi = 0;
			q->addPoint(0, nv, pi);
		}
		LeaveCriticalSection(&v->paramCs);
		return 1;
	}
	if (index <= 127)
		Vst3MidiShort(v, 0xc0 | ((index & 0x7f) << 8), 0);
	return 1;
}

int Vst3SetChannelProgram(Vst3Inst* v, int midiCh, int index)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!v || !v->ok) return 0;
	if (midiCh < 0) midiCh = 0;
	if (midiCh > 15) midiCh = 15;
	if (v->units) {
		UnitID uid = 0;
		if (v->units->getUnitByBus(kEvent, kInput, 0, midiCh, uid) == kResultOk)
			v->units->selectUnit(uid);
	}
	Vst3SetProgram(v, index);
	if (index >= 0 && index <= 127)
		Vst3MidiShort(v, (0xc0 | midiCh) | ((index & 0x7f) << 8), 0);
	return 1;
}

int Vst3ParamCount(Vst3Inst* v)
{
	return (v && v->ok && v->controller) ? (int)v->controller->getParameterCount() : 0;
}

int Vst3ParamName(Vst3Inst* v, int index, wchar_t* out, int outChars)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!out || outChars <= 0) return 0;
	out[0] = 0;
	if (!v || !v->ok || !v->controller || index < 0) return 0;
	ParameterInfo pi = {};
	if (v->controller->getParameterInfo(index, pi) != kResultOk) return 0;
	int i = 0;
	for (; i < outChars - 1 && i < 128 && pi.title[i]; ++i)
		out[i] = (wchar_t)pi.title[i];
	out[i] = 0;
	return out[0] ? 1 : 0;
}

int Vst3ParamDisplay(Vst3Inst* v, int index, wchar_t* out, int outChars)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!out || outChars <= 0) return 0;
	out[0] = 0;
	if (!v || !v->ok || !v->controller || index < 0) return 0;
	ParameterInfo pi = {};
	if (v->controller->getParameterInfo(index, pi) != kResultOk) return 0;
	String128 s = {};
	if (v->controller->getParamStringByValue(pi.id,
		v->controller->getParamNormalized(pi.id), s) == kResultOk) {
		int i = 0;
		for (; i < outChars - 1 && i < 128 && s[i]; ++i)
			out[i] = (wchar_t)s[i];
		out[i] = 0;
	}
	if (!out[0]) _snwprintf_s(out, outChars, _TRUNCATE, L"%.3f", v->controller->getParamNormalized(pi.id));
	return 1;
}

float Vst3GetParam(Vst3Inst* v, int index)
{
	using namespace Steinberg::Vst;
	if (!v || !v->ok || !v->controller || index < 0) return 0.0f;
	ParameterInfo pi = {};
	if (v->controller->getParameterInfo(index, pi) != Steinberg::kResultOk) return 0.0f;
	double x = v->controller->getParamNormalized(pi.id);
	if (x < 0.0) x = 0.0;
	if (x > 1.0) x = 1.0;
	return (float)x;
}

int Vst3SetParam(Vst3Inst* v, int index, float value01)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	if (!v || !v->ok || !v->controller || index < 0) return 0;
	ParameterInfo pi = {};
	if (v->controller->getParameterInfo(index, pi) != kResultOk) return 0;
	double x = value01;
	if (x < 0.0) x = 0.0;
	if (x > 1.0) x = 1.0;
	IEditControllerHostEditing* hostEdit = NULL;
	v->controller->queryInterface(IEditControllerHostEditing_iid, (void**)&hostEdit);
	if (hostEdit) hostEdit->beginEditFromHost(pi.id);
	v->controller->setParamNormalized(pi.id, x);
	if (hostEdit) {
		hostEdit->endEditFromHost(pi.id);
		hostEdit->release();
	}
	EnterCriticalSection(&v->paramCs);
	int32 qi = 0;
	IParamValueQueue* q = v->params.addParameterData(pi.id, qi);
	if (q) {
		int32 pt = 0;
		q->addPoint(0, x, pt);
	}
	LeaveCriticalSection(&v->paramCs);
	return 1;
}

int Vst3GetComponentState(Vst3Inst* v, unsigned char** outBytes, int* outLen)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (outBytes) *outBytes = NULL;
	if (outLen) *outLen = 0;
	if (!v || !v->ok || !v->component || !outBytes || !outLen) return 0;
	MemStream st;
	if (v->component->getState(&st) != kResultOk) return 0;
	int32 n = 0;
	BYTE* p = st.steal(&n);
	if (!p || n <= 0) { if (p) free(p); return 0; }
	*outBytes = p;
	*outLen = (int)n;
	return 1;
}

int Vst3GetControllerState(Vst3Inst* v, unsigned char** outBytes, int* outLen)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (outBytes) *outBytes = NULL;
	if (outLen) *outLen = 0;
	if (!v || !v->ok || !v->controller || !outBytes || !outLen) return 0;
	MemStream st;
	if (v->controller->getState(&st) != kResultOk) return 0;
	int32 n = 0;
	BYTE* p = st.steal(&n);
	if (!p || n <= 0) { if (p) free(p); return 0; }
	*outBytes = p;
	*outLen = (int)n;
	return 1;
}

int Vst3SetComponentState(Vst3Inst* v, const unsigned char* bytes, int len)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!v || !v->ok || !v->component || !bytes || len <= 0) return 0;
	MemStream st;
	if (st.assignCopy(bytes, len) != kResultOk) return 0;
	st.rewind();
	if (v->component->setState(&st) != kResultOk) return 0;
	if (v->controller) {
		st.rewind();
		v->controller->setComponentState(&st);
	}
	return 1;
}

int Vst3SetControllerState(Vst3Inst* v, const unsigned char* bytes, int len)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!v || !v->ok || !v->controller || !bytes || len <= 0) return 0;
	MemStream st;
	if (st.assignCopy(bytes, len) != kResultOk) return 0;
	st.rewind();
	if (v->controller->setState(&st) != kResultOk) return 0;
	return 1;
}

int Vst3ApplyStates(Vst3Inst* v,
	const unsigned char* comp, int compLen,
	const unsigned char* ctrl, int ctrlLen)
{
	using namespace Steinberg;
	using namespace Steinberg::Vst;
	using namespace Vst3Detail;
	if (!v || !v->ok || !v->component) return 0;
	if (!comp || compLen <= 0) return 0;
	MemStream stComp;
	if (stComp.assignCopy(comp, compLen) != kResultOk) return 0;
	stComp.rewind();
	if (v->component->setState(&stComp) != kResultOk) return 0;
	if (v->controller) {
		stComp.rewind();
		v->controller->setComponentState(&stComp);
		if (ctrl && ctrlLen > 0) {
			MemStream stCtrl;
			if (stCtrl.assignCopy(ctrl, ctrlLen) == kResultOk) {
				stCtrl.rewind();
				v->controller->setState(&stCtrl);
			}
		}
	}
	return 1;
}

const wchar_t* Vst3LastError()
{
	return Vst3Detail::g_vst3Fail;
}
