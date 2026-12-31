#include "vst3_host.hpp"

#include <windows.h>
#include <shlobj.h>

#pragma warning(push, 0)
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstattributes.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vstspeaker.h"
#pragma warning(pop)

// 同梱の vstinitiids.cpp に含まれない GUI 用インターフェースの IID (IPlugFrame をホストが実装するため必要)
namespace Steinberg {
DEF_CLASS_IID (IPlugFrame)
DEF_CLASS_IID (IPlugView)
}

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>

namespace clp {

namespace {

namespace fs = std::filesystem;
using namespace Steinberg;

constexpr int32 kVstMaxBlock = 4096;
constexpr int kVstScanDepth = 3;

std::wstring VstUtf8ToWide(const char* s) {
    if (!s || !*s) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    return w;
}

// SEH でプラグイン内の例外 (アクセス違反等) を捕捉する。fn 内では C++ オブジェクトを自由に使ってよい。
bool VstSehCall(void (*fn)(void*), void* ctx) {
    __try {
        fn(ctx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- ホスト側オブジェクト ----------------------------------------------------

// IAttributeList: プラグイン間のメッセージに載せる値の入れ物
class VstAttributeList final : public Vst::IAttributeList {
public:
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IAttributeList)
        QUERY_INTERFACE(_iid, obj, Vst::IAttributeList::iid, Vst::IAttributeList)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++m_ref; }
    uint32 PLUGIN_API release() override {
        uint32 r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    tresult PLUGIN_API setInt(AttrID id, int64 value) override {
        if (!id) return kInvalidArgument;
        Value& v = m_map[id];
        v = Value{};
        v.kind = kInt;
        v.i = value;
        return kResultOk;
    }
    tresult PLUGIN_API getInt(AttrID id, int64& value) override {
        const Value* v = Find(id, kInt);
        if (!v) return kResultFalse;
        value = v->i;
        return kResultOk;
    }
    tresult PLUGIN_API setFloat(AttrID id, double value) override {
        if (!id) return kInvalidArgument;
        Value& v = m_map[id];
        v = Value{};
        v.kind = kFloat;
        v.f = value;
        return kResultOk;
    }
    tresult PLUGIN_API getFloat(AttrID id, double& value) override {
        const Value* v = Find(id, kFloat);
        if (!v) return kResultFalse;
        value = v->f;
        return kResultOk;
    }
    tresult PLUGIN_API setString(AttrID id, const Vst::TChar* string) override {
        if (!id || !string) return kInvalidArgument;
        Value& v = m_map[id];
        v = Value{};
        v.kind = kString;
        v.s.assign(reinterpret_cast<const char16_t*>(string));
        return kResultOk;
    }
    tresult PLUGIN_API getString(AttrID id, Vst::TChar* string, uint32 sizeInBytes) override {
        const Value* v = Find(id, kString);
        if (!v || !string || sizeInBytes < sizeof(Vst::TChar)) return kResultFalse;
        size_t cap = sizeInBytes / sizeof(Vst::TChar) - 1;
        size_t n = std::min(cap, v->s.size());
        std::memcpy(string, v->s.data(), n * sizeof(Vst::TChar));
        string[n] = 0;
        return kResultOk;
    }
    tresult PLUGIN_API setBinary(AttrID id, const void* data, uint32 sizeInBytes) override {
        if (!id || (!data && sizeInBytes > 0)) return kInvalidArgument;
        Value& v = m_map[id];
        v = Value{};
        v.kind = kBinary;
        const uint8_t* p = static_cast<const uint8_t*>(data);
        v.b.assign(p, p + sizeInBytes);
        return kResultOk;
    }
    tresult PLUGIN_API getBinary(AttrID id, const void*& data, uint32& sizeInBytes) override {
        const Value* v = Find(id, kBinary);
        if (!v) return kResultFalse;
        data = v->b.data();
        sizeInBytes = static_cast<uint32>(v->b.size());
        return kResultOk;
    }
private:
    enum Kind { kNone, kInt, kFloat, kString, kBinary };
    struct Value {
        Kind kind = kNone;
        int64 i = 0;
        double f = 0.0;
        std::u16string s;
        std::vector<uint8_t> b;
    };
    const Value* Find(AttrID id, Kind kind) const {
        if (!id) return nullptr;
        auto it = m_map.find(id);
        return (it != m_map.end() && it->second.kind == kind) ? &it->second : nullptr;
    }
    std::map<std::string, Value> m_map;
    std::atomic<uint32> m_ref{1};
};

// IMessage: コンポーネントとコントローラの間で受け渡すメッセージ
class VstMessage final : public Vst::IMessage {
public:
    VstMessage() : m_attrs(new VstAttributeList()) {}
    ~VstMessage() { m_attrs->release(); }
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IMessage)
        QUERY_INTERFACE(_iid, obj, Vst::IMessage::iid, Vst::IMessage)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++m_ref; }
    uint32 PLUGIN_API release() override {
        uint32 r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    FIDString PLUGIN_API getMessageID() override { return m_id.c_str(); }
    void PLUGIN_API setMessageID(FIDString id) override { m_id = id ? id : ""; }
    Vst::IAttributeList* PLUGIN_API getAttributes() override { return m_attrs; }
private:
    std::string m_id;
    VstAttributeList* m_attrs;
    std::atomic<uint32> m_ref{1};
};

// IBStream: メモリ上のストリーム (コンポーネントの状態をコントローラへ渡す)
class VstMemStream final : public IBStream {
public:
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, IBStream)
        QUERY_INTERFACE(_iid, obj, IBStream::iid, IBStream)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++m_ref; }
    uint32 PLUGIN_API release() override {
        uint32 r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    tresult PLUGIN_API read(void* buffer, int32 numBytes, int32* numBytesRead) override {
        if (!buffer || numBytes < 0) return kInvalidArgument;
        int64 avail = static_cast<int64>(m_data.size()) - m_pos;
        int32 n = static_cast<int32>(std::max<int64>(0, std::min<int64>(numBytes, avail)));
        if (n > 0) std::memcpy(buffer, m_data.data() + m_pos, static_cast<size_t>(n));
        m_pos += n;
        if (numBytesRead) *numBytesRead = n;
        return kResultOk;
    }
    tresult PLUGIN_API write(void* buffer, int32 numBytes, int32* numBytesWritten) override {
        if (!buffer || numBytes < 0) return kInvalidArgument;
        size_t end = static_cast<size_t>(m_pos) + static_cast<size_t>(numBytes);
        if (end > kMaxBytes) return kOutOfMemory;
        if (m_data.size() < end) m_data.resize(end);
        if (numBytes > 0) std::memcpy(m_data.data() + m_pos, buffer, static_cast<size_t>(numBytes));
        m_pos += numBytes;
        if (numBytesWritten) *numBytesWritten = numBytes;
        return kResultOk;
    }
    tresult PLUGIN_API seek(int64 pos, int32 mode, int64* result) override {
        int64 base = 0;
        if (mode == kIBSeekCur) base = m_pos;
        else if (mode == kIBSeekEnd) base = static_cast<int64>(m_data.size());
        else if (mode != kIBSeekSet) return kInvalidArgument;
        int64 np = base + pos;
        if (np < 0 || np > static_cast<int64>(kMaxBytes)) return kInvalidArgument;
        m_pos = np;
        if (result) *result = m_pos;
        return kResultOk;
    }
    tresult PLUGIN_API tell(int64* pos) override {
        if (!pos) return kInvalidArgument;
        *pos = m_pos;
        return kResultOk;
    }
    void Rewind() { m_pos = 0; }
private:
    static constexpr size_t kMaxBytes = 64u * 1024u * 1024u;
    std::vector<uint8_t> m_data;
    int64 m_pos = 0;
    std::atomic<uint32> m_ref{1};
};

// process() の呼び出し中だけ有効なスタック上のオブジェクト (参照カウントは無視)
class VstParamQueue final : public Vst::IParamValueQueue {
public:
    Vst::ParamID id = 0;
    std::vector<std::pair<int32, Vst::ParamValue>> points;
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IParamValueQueue)
        QUERY_INTERFACE(_iid, obj, Vst::IParamValueQueue::iid, Vst::IParamValueQueue)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return static_cast<int32>(points.size()); }
    tresult PLUGIN_API getPoint(int32 index, int32& sampleOffset, Vst::ParamValue& value) override {
        if (index < 0 || index >= static_cast<int32>(points.size())) return kResultFalse;
        sampleOffset = points[static_cast<size_t>(index)].first;
        value = points[static_cast<size_t>(index)].second;
        return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32 sampleOffset, Vst::ParamValue value, int32& index) override {
        points.emplace_back(sampleOffset, value);
        index = static_cast<int32>(points.size()) - 1;
        return kResultOk;
    }
};

// 画面側の操作 (performEdit) を、次の process() に載せるパラメータ変更として保持する
class VstParamChanges final : public Vst::IParameterChanges {
public:
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IParameterChanges)
        QUERY_INTERFACE(_iid, obj, Vst::IParameterChanges::iid, Vst::IParameterChanges)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    int32 PLUGIN_API getParameterCount() override { return static_cast<int32>(m_used); }
    Vst::IParamValueQueue* PLUGIN_API getParameterData(int32 index) override {
        if (index < 0 || static_cast<size_t>(index) >= m_used) return nullptr;
        return &m_queues[static_cast<size_t>(index)];
    }
    Vst::IParamValueQueue* PLUGIN_API addParameterData(const Vst::ParamID&, int32& index) override {
        index = 0;
        return nullptr;   // 出力方向のパラメータ変更は受け付けない
    }
    void Clear() { m_used = 0; }
    // 同じ ID は最後の値だけを残す (オフセットは先頭)
    void Set(Vst::ParamID id, Vst::ParamValue value) {
        for (size_t i = 0; i < m_used; ++i) {
            if (m_queues[i].id == id) {
                m_queues[i].points.assign(1, std::make_pair(0, value));
                return;
            }
        }
        if (m_used == m_queues.size()) m_queues.emplace_back();
        VstParamQueue& q = m_queues[m_used++];
        q.id = id;
        q.points.assign(1, std::make_pair(0, value));
    }
private:
    std::vector<VstParamQueue> m_queues;
    size_t m_used = 0;
};

class VstHostApp final : public Vst::IHostApplication {
public:
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IHostApplication)
        QUERY_INTERFACE(_iid, obj, Vst::IHostApplication::iid, Vst::IHostApplication)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++m_ref; }
    uint32 PLUGIN_API release() override {
        uint32 r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    tresult PLUGIN_API getName(Vst::String128 name) override {
        const wchar_t* src = L"ChordLaunch";
        size_t i = 0;
        for (; src[i] && i < 127; ++i) name[i] = static_cast<char16>(src[i]);
        name[i] = 0;
        return kResultOk;
    }
    tresult PLUGIN_API createInstance(TUID cid, TUID _iid, void** obj) override {
        if (!obj) return kInvalidArgument;
        *obj = nullptr;
        if (FUnknownPrivate::iidEqual(cid, Vst::IMessage::iid) && FUnknownPrivate::iidEqual(_iid, Vst::IMessage::iid)) {
            *obj = static_cast<Vst::IMessage*>(new VstMessage());
            return kResultOk;
        }
        if (FUnknownPrivate::iidEqual(cid, Vst::IAttributeList::iid) && FUnknownPrivate::iidEqual(_iid, Vst::IAttributeList::iid)) {
            *obj = static_cast<Vst::IAttributeList*>(new VstAttributeList());
            return kResultOk;
        }
        return kNotImplemented;
    }
private:
    std::atomic<uint32> m_ref{1};
};

class VstComponentHandler final : public Vst::IComponentHandler {
public:
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IComponentHandler)
        QUERY_INTERFACE(_iid, obj, Vst::IComponentHandler::iid, Vst::IComponentHandler)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++m_ref; }
    uint32 PLUGIN_API release() override {
        uint32 r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    tresult PLUGIN_API beginEdit(Vst::ParamID) override { return kResultOk; }
    tresult PLUGIN_API performEdit(Vst::ParamID id, Vst::ParamValue value) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pending[id] = value;   // 同じ ID は最新値のみ保持する
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(Vst::ParamID) override { return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }

    // オーディオスレッドから呼ぶ。溜まった操作を out へ移す
    void Drain(VstParamChanges& out) {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& kv : m_pending) out.Set(kv.first, kv.second);
        m_pending.clear();
    }
private:
    std::mutex m_mutex;
    std::map<Vst::ParamID, Vst::ParamValue> m_pending;
    std::atomic<uint32> m_ref{1};
};

// IPlugFrame: プラグイン画面からのサイズ変更要求をホストのウィンドウへ橋渡しする
class VstPlugFrame final : public IPlugFrame {
public:
    using ResizeFn = bool (*)(void* owner, ViewRect* rect);
    VstPlugFrame(void* owner, ResizeFn fn) : m_owner(owner), m_fn(fn) {}
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, IPlugFrame)
        QUERY_INTERFACE(_iid, obj, IPlugFrame::iid, IPlugFrame)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++m_ref; }
    uint32 PLUGIN_API release() override {
        uint32 r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    tresult PLUGIN_API resizeView(IPlugView*, ViewRect* newSize) override {
        return (m_fn && m_fn(m_owner, newSize)) ? kResultOk : kResultFalse;
    }
private:
    void* m_owner;
    ResizeFn m_fn;
    std::atomic<uint32> m_ref{1};
};

// process() の呼び出し中だけ有効なスタック上のオブジェクト (参照カウントは無視)
class VstEventList final : public Vst::IEventList {
public:
    std::vector<Vst::Event> events;
    tresult PLUGIN_API queryInterface(const TUID _iid, void** obj) override {
        QUERY_INTERFACE(_iid, obj, FUnknown::iid, Vst::IEventList)
        QUERY_INTERFACE(_iid, obj, Vst::IEventList::iid, Vst::IEventList)
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    int32 PLUGIN_API getEventCount() override { return static_cast<int32>(events.size()); }
    tresult PLUGIN_API getEvent(int32 index, Vst::Event& e) override {
        if (index < 0 || index >= static_cast<int32>(events.size())) return kInvalidArgument;
        e = events[static_cast<size_t>(index)];
        return kResultOk;
    }
    tresult PLUGIN_API addEvent(Vst::Event&) override { return kResultFalse; }
};

// ---- モジュール (DLL) --------------------------------------------------------

struct VstModule {
    using InitFn = bool(PLUGIN_API*)();
    using FactoryFn = IPluginFactory*(PLUGIN_API*)();

    HMODULE lib = nullptr;
    IPluginFactory* factory = nullptr;
    InitFn exitDll = nullptr;

    bool Open(const std::wstring& path) {
        lib = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!lib) return false;
        auto init = reinterpret_cast<InitFn>(GetProcAddress(lib, "InitDll"));
        exitDll = reinterpret_cast<InitFn>(GetProcAddress(lib, "ExitDll"));
        auto getFactory = reinterpret_cast<FactoryFn>(GetProcAddress(lib, "GetPluginFactory"));
        if (!getFactory || (init && !init())) {
            exitDll = nullptr;
            FreeLibrary(lib);
            lib = nullptr;
            return false;
        }
        factory = getFactory();
        if (!factory) {
            Close();
            return false;
        }
        return true;
    }
    void Close() {
        if (factory) { factory->release(); factory = nullptr; }
        if (exitDll) { exitDll(); exitDll = nullptr; }
        if (lib) { FreeLibrary(lib); lib = nullptr; }
    }
};

// バス構成がインストゥルメントか検査する (メイン音声入力なし、音声出力あり、イベント入力あり)
bool VstCheckInstrumentBuses(IPluginFactory* factory, const char8* cid, Vst::IHostApplication* host) {
    Vst::IComponent* comp = nullptr;
    if (factory->createInstance(cid, Vst::IComponent::iid, reinterpret_cast<void**>(&comp)) != kResultOk || !comp) {
        return false;
    }
    bool ok = false;
    if (comp->initialize(host) == kResultOk) {
        int32 audioIn = comp->getBusCount(Vst::kAudio, Vst::kInput);
        bool mainIn = false;
        for (int32 i = 0; i < audioIn; ++i) {
            Vst::BusInfo bi{};
            if (comp->getBusInfo(Vst::kAudio, Vst::kInput, i, bi) == kResultOk && bi.busType == Vst::kMain) mainIn = true;
        }
        ok = !mainIn && comp->getBusCount(Vst::kAudio, Vst::kOutput) > 0 &&
             comp->getBusCount(Vst::kEvent, Vst::kInput) > 0;
        comp->terminate();
    }
    comp->release();
    return ok;
}

struct VstProbeCtx {
    std::wstring path;
    std::vector<Vst3PluginInfo>* out = nullptr;
};

void VstProbeThunk(void* p) {
    auto* ctx = static_cast<VstProbeCtx*>(p);
    VstModule mod;
    if (!mod.Open(ctx->path)) return;

    VstHostApp* host = new VstHostApp();
    IPluginFactory2* f2 = nullptr;
    mod.factory->queryInterface(IPluginFactory2::iid, reinterpret_cast<void**>(&f2));
    if (f2) {
        int32 n = mod.factory->countClasses();
        for (int32 i = 0; i < n; ++i) {
            PClassInfo2 ci{};
            if (f2->getClassInfo2(i, &ci) != kResultOk) continue;
            if (std::strcmp(ci.category, kVstAudioEffectClass) != 0) continue;
            if (!std::strstr(ci.subCategories, Vst::PlugType::kInstrument)) continue;   // エフェクトは除外
            if (!VstCheckInstrumentBuses(mod.factory, ci.cid, host)) continue;
            Vst3PluginInfo info;
            info.path = ctx->path;
            info.name = VstUtf8ToWide(ci.name);
            info.vendor = VstUtf8ToWide(ci.vendor);
            std::memcpy(info.classId.data(), ci.cid, 16);
            ctx->out->push_back(std::move(info));
        }
        f2->release();
    }
    host->release();
    mod.Close();
}

} // namespace

// ---- 読込済みプラグインの状態 -------------------------------------------------

struct Vst3Backend::Impl {
    VstModule mod;
    VstHostApp* host = nullptr;
    VstComponentHandler* handler = nullptr;
    Vst::IComponent* comp = nullptr;
    Vst::IAudioProcessor* proc = nullptr;
    Vst::IEditController* ctrl = nullptr;
    Vst::IConnectionPoint* cpComp = nullptr;
    Vst::IConnectionPoint* cpCtrl = nullptr;
    bool ctrlIsComp = false;
    bool active = false;
    bool processing = false;
    int outChannels = 2;
    double sampleRate = 48000.0;
    int64 sampleCounter = 0;
    std::wstring name;
    std::atomic<bool> loaded{false};
    std::atomic<bool> faulted{false};

    std::mutex evMutex;
    std::vector<Vst::Event> pending;
    std::set<int> held;

    VstEventList events;
    VstParamChanges params;
    std::vector<std::vector<float>> extra;   // 3ch 目以降とモノラル用の退避バッファ

    // プラグイン画面 (UI スレッドのみが触る)
    HWND editorWnd = nullptr;
    IPlugView* view = nullptr;
    VstPlugFrame* frame = nullptr;
    bool viewResizable = false;
    bool inResize = false;
};

namespace {

struct VstLoadCtx {
    Vst3Backend::Impl* im = nullptr;
    const Vst3PluginInfo* info = nullptr;
    const wchar_t* error = nullptr;
};

void VstTeardownThunk(void* p) {
    auto* im = static_cast<Vst3Backend::Impl*>(p);
    if (im->proc && im->processing) im->proc->setProcessing(false);
    if (im->comp && im->active) im->comp->setActive(false);
    im->processing = false;
    im->active = false;
    if (im->cpComp && im->cpCtrl) {
        im->cpComp->disconnect(im->cpCtrl);
        im->cpCtrl->disconnect(im->cpComp);
    }
    if (im->cpCtrl) { im->cpCtrl->release(); im->cpCtrl = nullptr; }
    if (im->cpComp) { im->cpComp->release(); im->cpComp = nullptr; }
    if (im->ctrl) {
        if (!im->ctrlIsComp) im->ctrl->terminate();
        im->ctrl->release();
        im->ctrl = nullptr;
    }
    if (im->proc) { im->proc->release(); im->proc = nullptr; }
    if (im->comp) {
        im->comp->terminate();
        im->comp->release();
        im->comp = nullptr;
    }
    if (im->handler) { im->handler->release(); im->handler = nullptr; }
    if (im->host) { im->host->release(); im->host = nullptr; }
    im->mod.Close();
}

void VstLoadThunk(void* p) {
    auto* c = static_cast<VstLoadCtx*>(p);
    Vst3Backend::Impl* im = c->im;
    const char8* cid = reinterpret_cast<const char8*>(c->info->classId.data());

    if (!im->mod.Open(c->info->path)) { c->error = L"プラグインの DLL を読み込めません。"; return; }
    im->host = new VstHostApp();
    im->handler = new VstComponentHandler();

    if (im->mod.factory->createInstance(cid, Vst::IComponent::iid, reinterpret_cast<void**>(&im->comp)) != kResultOk || !im->comp) {
        c->error = L"プラグインのインスタンスを生成できません。";
        return;
    }
    if (im->comp->initialize(im->host) != kResultOk) { c->error = L"プラグインの初期化に失敗しました。"; return; }
    if (im->comp->queryInterface(Vst::IAudioProcessor::iid, reinterpret_cast<void**>(&im->proc)) != kResultOk || !im->proc) {
        c->error = L"オーディオ処理インターフェースがありません。";
        return;
    }

    // エディットコントローラ (単一コンポーネント型、または別クラス型)
    if (im->comp->queryInterface(Vst::IEditController::iid, reinterpret_cast<void**>(&im->ctrl)) == kResultOk && im->ctrl) {
        im->ctrlIsComp = true;
    } else {
        im->ctrl = nullptr;
        TUID ccid{};
        if (im->comp->getControllerClassId(ccid) == kResultOk &&
            im->mod.factory->createInstance(ccid, Vst::IEditController::iid, reinterpret_cast<void**>(&im->ctrl)) == kResultOk && im->ctrl) {
            if (im->ctrl->initialize(im->host) != kResultOk) {
                im->ctrl->release();
                im->ctrl = nullptr;
            }
        }
    }
    if (im->ctrl) {
        im->ctrl->setComponentHandler(im->handler);
        if (!im->ctrlIsComp) {
            im->comp->queryInterface(Vst::IConnectionPoint::iid, reinterpret_cast<void**>(&im->cpComp));
            im->ctrl->queryInterface(Vst::IConnectionPoint::iid, reinterpret_cast<void**>(&im->cpCtrl));
            if (im->cpComp && im->cpCtrl) {
                im->cpComp->connect(im->cpCtrl);
                im->cpCtrl->connect(im->cpComp);
            }
            // コンポーネントの初期状態をコントローラへ渡す (画面の表示値を合わせる)
            VstMemStream* state = new VstMemStream();
            if (im->comp->getState(state) == kResultOk) {
                state->Rewind();
                im->ctrl->setComponentState(state);
            }
            state->release();
        }
    }

    // 出力はステレオを要求し、プラグインが返した構成のチャンネル数に従う
    Vst::SpeakerArrangement out = Vst::SpeakerArr::kStereo;
    im->proc->setBusArrangements(nullptr, 0, &out, 1);
    Vst::SpeakerArrangement cur = 0;
    int ch = 2;
    if (im->proc->getBusArrangement(Vst::kOutput, 0, cur) == kResultOk && cur != 0) {
        ch = 0;
        for (Vst::SpeakerArrangement bits = cur; bits; bits &= bits - 1) ++ch;
    }
    im->outChannels = std::clamp(ch, 1, 8);
    im->comp->activateBus(Vst::kAudio, Vst::kOutput, 0, true);
    im->comp->activateBus(Vst::kEvent, Vst::kInput, 0, true);

    if (im->proc->canProcessSampleSize(Vst::kSample32) != kResultOk) { c->error = L"32bit 浮動小数点処理に非対応です。"; return; }
    Vst::ProcessSetup setup{ Vst::kRealtime, Vst::kSample32, kVstMaxBlock, im->sampleRate };
    if (im->proc->setupProcessing(setup) != kResultOk) { c->error = L"処理の準備に失敗しました。"; return; }

    im->extra.assign(static_cast<size_t>(std::max(im->outChannels, 3)), std::vector<float>(kVstMaxBlock, 0.0f));
    if (im->comp->setActive(true) != kResultOk) { c->error = L"プラグインを有効化できません。"; return; }
    im->active = true;
    im->proc->setProcessing(true);   // 未実装 (kNotImplemented) のプラグインもあるため結果は無視する
    im->processing = true;
}

struct VstRenderCtx {
    Vst3Backend::Impl* im;
    float* left;
    float* right;
    uint32_t frames;
};

void VstRenderThunk(void* p) {
    auto* c = static_cast<VstRenderCtx*>(p);
    Vst3Backend::Impl* im = c->im;

    {
        std::lock_guard<std::mutex> lock(im->evMutex);
        im->events.events.swap(im->pending);
        im->pending.clear();
    }
    im->params.Clear();
    if (im->handler) im->handler->Drain(im->params);   // 画面で操作されたパラメータを最初のブロックに載せる

    uint32_t done = 0;
    while (done < c->frames) {
        int32 n = static_cast<int32>(std::min<uint32_t>(c->frames - done, static_cast<uint32_t>(kVstMaxBlock)));
        float* chans[8] = {};
        for (int i = 0; i < im->outChannels; ++i) chans[i] = im->extra[static_cast<size_t>(i)].data();
        if (im->outChannels >= 2) {
            chans[0] = c->left + done;
            chans[1] = c->right + done;
        }
        Vst::AudioBusBuffers bus{};
        bus.numChannels = im->outChannels;
        bus.channelBuffers32 = chans;

        Vst::ProcessContext pc{};
        pc.state = Vst::ProcessContext::kPlaying | Vst::ProcessContext::kTempoValid;
        pc.sampleRate = im->sampleRate;
        pc.projectTimeSamples = im->sampleCounter;
        pc.tempo = 120.0;

        Vst::ProcessData data;
        data.processMode = Vst::kRealtime;
        data.symbolicSampleSize = Vst::kSample32;
        data.numSamples = n;
        data.numOutputs = 1;
        data.outputs = &bus;
        data.inputEvents = &im->events;
        data.inputParameterChanges = &im->params;
        data.processContext = &pc;
        im->proc->process(data);

        if (im->outChannels == 1) {   // モノラル出力は両チャンネルへ複製する
            const float* src = im->extra[0].data();
            for (int32 i = 0; i < n; ++i) {
                c->left[done + static_cast<uint32_t>(i)] = src[i];
                c->right[done + static_cast<uint32_t>(i)] = src[i];
            }
        }
        im->events.events.clear();   // イベントとパラメータ変更は最初のブロックにのみ載せる
        im->params.Clear();
        im->sampleCounter += n;
        done += static_cast<uint32_t>(n);
    }
}

// ---- プラグイン画面 ------------------------------------------------------------

constexpr wchar_t kVstEditorClass[] = L"CLP_Vst3Editor";

struct VstSizeCtx {
    IPlugView* view;
    ViewRect rect;
};

void VstOnSizeThunk(void* p) {
    auto* c = static_cast<VstSizeCtx*>(p);
    c->view->onSize(&c->rect);
}

void VstNotifySize(IPlugView* view, int w, int h) {
    VstSizeCtx ctx{ view, ViewRect(0, 0, w, h) };
    VstSehCall(&VstOnSizeThunk, &ctx);
}

void VstEditorCleanupThunk(void* p) {
    auto* im = static_cast<Vst3Backend::Impl*>(p);
    IPlugView* v = im->view;
    im->view = nullptr;
    if (v) {
        v->removed();
        v->setFrame(nullptr);
        v->release();
    }
}

// 画面 (IPlugView) を取り外して解放する。ウィンドウ自体は呼び出し側が扱う
void VstEditorCleanup(Vst3Backend::Impl* im) {
    VstSehCall(&VstEditorCleanupThunk, im);   // プラグインが異常終了しても処理を続ける
    if (im->frame) {
        im->frame->release();
        im->frame = nullptr;
    }
}

// プラグインからのサイズ変更要求。ホストのウィンドウを合わせ、onSize で通知する
bool VstEditorApplyResize(void* owner, ViewRect* nr) {
    auto* im = static_cast<Vst3Backend::Impl*>(owner);
    if (!im->editorWnd || !nr) return false;
    int w = nr->getWidth();
    int h = nr->getHeight();
    if (w < 16 || h < 16 || w > 16384 || h > 16384) return false;
    RECT wr{ 0, 0, w, h };
    AdjustWindowRectEx(&wr, static_cast<DWORD>(GetWindowLongPtrW(im->editorWnd, GWL_STYLE)), FALSE, 0);
    im->inResize = true;
    SetWindowPos(im->editorWnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    im->inResize = false;
    if (im->view) VstNotifySize(im->view, w, h);
    return true;
}

LRESULT CALLBACK VstEditorWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* im = reinterpret_cast<Vst3Backend::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        break;
    case WM_SIZE:
        if (im && im->view && im->viewResizable && !im->inResize && wp != SIZE_MINIMIZED) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            VstNotifySize(im->view, rc.right, rc.bottom);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (im) {
            VstEditorCleanup(im);   // 子ウィンドウが破棄される前に removed() を呼ぶ
            im->editorWnd = nullptr;
        }
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

struct VstEditorOpenCtx {
    Vst3Backend::Impl* im = nullptr;
    HWND owner = nullptr;
    const wchar_t* error = nullptr;
};

void VstEditorOpenThunk(void* p) {
    auto* c = static_cast<VstEditorOpenCtx*>(p);
    Vst3Backend::Impl* im = c->im;

    IPlugView* v = im->ctrl->createView(Vst::ViewType::kEditor);
    if (!v) { c->error = L"このプラグインは画面を持っていません。"; return; }
    if (v->isPlatformTypeSupported(kPlatformTypeHWND) != kResultTrue) {
        v->release();
        c->error = L"このプラグインの画面は Windows 形式 (HWND) に対応していません。";
        return;
    }
    int w = 640, h = 480;
    ViewRect r;
    if (v->getSize(&r) == kResultOk && r.getWidth() >= 16 && r.getHeight() >= 16) {
        w = r.getWidth();
        h = r.getHeight();
    }
    bool resizable = (v->canResize() == kResultTrue);

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &VstEditorWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = kVstEditorClass;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            v->release();
            c->error = L"画面用のウィンドウを登録できません。";
            return;
        }
        registered = true;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | (resizable ? (WS_THICKFRAME | WS_MAXIMIZEBOX) : 0);
    RECT wr{ 0, 0, w, h };
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int ww = wr.right - wr.left;
    int hh = wr.bottom - wr.top;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    RECT orc{};
    if (c->owner && GetWindowRect(c->owner, &orc)) {
        x = std::max<int>(0, static_cast<int>(orc.left) + static_cast<int>((orc.right - orc.left) - ww) / 2);
        y = std::max<int>(0, static_cast<int>(orc.top) + static_cast<int>((orc.bottom - orc.top) - hh) / 2);
    }
    HWND wnd = CreateWindowExW(0, kVstEditorClass, im->name.c_str(), style, x, y, ww, hh, c->owner, nullptr,
                               GetModuleHandleW(nullptr), im);
    if (!wnd) {
        v->release();
        c->error = L"画面用のウィンドウを作成できません。";
        return;
    }
    im->editorWnd = wnd;
    im->viewResizable = resizable;

    VstPlugFrame* frame = new VstPlugFrame(im, &VstEditorApplyResize);
    v->setFrame(frame);
    if (v->attached(wnd, kPlatformTypeHWND) != kResultOk) {
        v->setFrame(nullptr);
        v->release();
        frame->release();
        DestroyWindow(wnd);   // WM_DESTROY で editorWnd が空になる (view 未設定のため解放処理は何もしない)
        c->error = L"プラグインの画面を表示できませんでした。";
        return;
    }
    im->view = v;
    im->frame = frame;
    ShowWindow(wnd, SW_SHOW);
}

void VstCollectModules(const fs::path& dir, int depth, std::vector<std::wstring>& out) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        std::error_code ec2;
        bool isDir = it->is_directory(ec2);
        if (_wcsicmp(p.extension().c_str(), L".vst3") == 0) {
            if (!isDir) {
                out.push_back(p.wstring());
            } else {
                fs::path dll = p / L"Contents" / L"x86_64-win" / p.filename();   // バンドル形式
                if (fs::is_regular_file(dll, ec2)) out.push_back(dll.wstring());
            }
        } else if (isDir && depth < kVstScanDepth) {
            VstCollectModules(p, depth + 1, out);
        }
    }
}

std::wstring VstEnvPath(const wchar_t* name, const wchar_t* suffix) {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    return std::wstring(buf) + suffix;
}

void VstNoteEvent(std::vector<Vst::Event>& q, bool on, int note, float velocity) {
    Vst::Event e{};
    e.busIndex = 0;
    e.sampleOffset = 0;
    e.ppqPosition = 0;
    e.flags = Vst::Event::kIsLive;
    if (on) {
        e.type = Vst::Event::kNoteOnEvent;
        e.noteOn.channel = 0;
        e.noteOn.pitch = static_cast<int16>(note);
        e.noteOn.tuning = 0.0f;
        e.noteOn.velocity = velocity;
        e.noteOn.length = 0;
        e.noteOn.noteId = -1;
    } else {
        e.type = Vst::Event::kNoteOffEvent;
        e.noteOff.channel = 0;
        e.noteOff.pitch = static_cast<int16>(note);
        e.noteOff.velocity = 0.0f;
        e.noteOff.noteId = -1;
        e.noteOff.tuning = 0.0f;
    }
    q.push_back(e);
}

} // namespace

std::vector<std::wstring> DefaultVst3Dirs() {
    std::vector<std::wstring> dirs;
    std::wstring a = VstEnvPath(L"CommonProgramFiles", L"\\VST3");
    std::wstring b = VstEnvPath(L"LOCALAPPDATA", L"\\Programs\\Common\\VST3");
    if (!a.empty()) dirs.push_back(a);
    if (!b.empty()) dirs.push_back(b);
    return dirs;
}

std::vector<Vst3PluginInfo> ScanVst3Instruments(const std::vector<std::wstring>& dirs, Vst3ScanControl* control) {
    std::vector<std::wstring> paths;
    for (const auto& d : dirs) {
        if (control && control->cancel.load()) break;
        VstCollectModules(fs::path(d), 0, paths);
    }
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    if (control) {
        control->done.store(0);
        control->total.store(static_cast<int>(paths.size()));
    }

    std::vector<Vst3PluginInfo> result;
    for (const auto& path : paths) {
        if (control && control->cancel.load()) break;
        VstProbeCtx ctx;
        ctx.path = path;
        ctx.out = &result;
        VstSehCall(&VstProbeThunk, &ctx);   // 異常終了したプラグインは結果に含めない
        if (control) control->done.fetch_add(1);
    }
    std::sort(result.begin(), result.end(), [](const Vst3PluginInfo& x, const Vst3PluginInfo& y) {
        return _wcsicmp(x.name.c_str(), y.name.c_str()) < 0;
    });
    return result;
}

Vst3Backend::Vst3Backend() : m_impl(std::make_unique<Impl>()) {}

Vst3Backend::~Vst3Backend() { Unload(); }

bool Vst3Backend::Load(const Vst3PluginInfo& info, float sampleRate, std::wstring& error) {
    Unload();
    m_impl->sampleRate = sampleRate > 8000.0f ? static_cast<double>(sampleRate) : 48000.0;
    VstLoadCtx ctx;
    ctx.im = m_impl.get();
    ctx.info = &info;
    bool survived = VstSehCall(&VstLoadThunk, &ctx);
    if (!survived || ctx.error) {
        error = survived ? ctx.error : L"プラグインが読込中に異常終了しました。";
        VstSehCall(&VstTeardownThunk, m_impl.get());
        m_impl = std::make_unique<Impl>();
        return false;
    }
    m_impl->name = info.name;
    m_impl->loaded.store(true);
    return true;
}

void Vst3Backend::Unload() {
    CloseEditor();   // 画面を先に閉じてから、プラグインを解放する
    if (!m_impl->loaded.load() && !m_impl->mod.lib) return;
    m_impl->loaded.store(false);
    VstSehCall(&VstTeardownThunk, m_impl.get());
    m_impl = std::make_unique<Impl>();
}

bool Vst3Backend::IsLoaded() const { return m_impl->loaded.load(); }
bool Vst3Backend::IsFaulted() const { return m_impl->faulted.load(); }
const std::wstring& Vst3Backend::Name() const { return m_impl->name; }

bool Vst3Backend::HasEditor() const { return m_impl->loaded.load() && m_impl->ctrl != nullptr; }

bool Vst3Backend::IsEditorOpen() const { return m_impl->editorWnd && IsWindow(m_impl->editorWnd); }

bool Vst3Backend::OpenEditor(void* ownerHwnd, std::wstring& error) {
    Impl* im = m_impl.get();
    if (!HasEditor()) {
        error = L"画面を開けるプラグインが読み込まれていません。";
        return false;
    }
    if (IsEditorOpen()) {
        ShowWindow(im->editorWnd, SW_SHOWNORMAL);
        SetForegroundWindow(im->editorWnd);
        return true;
    }
    VstEditorOpenCtx ctx;
    ctx.im = im;
    ctx.owner = static_cast<HWND>(ownerHwnd);
    if (!VstSehCall(&VstEditorOpenThunk, &ctx)) {
        CloseEditor();
        error = L"プラグインが画面の作成中に異常終了しました。";
        return false;
    }
    if (ctx.error) {
        error = ctx.error;
        return false;
    }
    return true;
}

void Vst3Backend::CloseEditor() {
    Impl* im = m_impl.get();
    if (im->editorWnd) {
        if (IsWindow(im->editorWnd)) DestroyWindow(im->editorWnd);   // WM_DESTROY で画面を取り外す
        im->editorWnd = nullptr;
    }
    VstEditorCleanup(im);
}

void Vst3Backend::NoteOn(int note, float velocity) {
    if (!m_impl->loaded.load() || note < 0 || note > 127) return;
    std::lock_guard<std::mutex> lock(m_impl->evMutex);
    if (m_impl->held.count(note)) VstNoteEvent(m_impl->pending, false, note, 0.0f);
    VstNoteEvent(m_impl->pending, true, note, std::clamp(velocity, 0.0f, 1.0f));
    m_impl->held.insert(note);
}

void Vst3Backend::NoteOff(int note) {
    if (!m_impl->loaded.load()) return;
    std::lock_guard<std::mutex> lock(m_impl->evMutex);
    if (m_impl->held.erase(note)) VstNoteEvent(m_impl->pending, false, note, 0.0f);
}

void Vst3Backend::PlayChord(const std::vector<int>& notes, float velocity) {
    if (!m_impl->loaded.load()) return;
    std::lock_guard<std::mutex> lock(m_impl->evMutex);
    // 新しいコードに含まれない発音中の音を止め、含まれる音は再トリガーする (内蔵シンセと同じ挙動)
    for (auto it = m_impl->held.begin(); it != m_impl->held.end();) {
        if (std::find(notes.begin(), notes.end(), *it) == notes.end()) {
            VstNoteEvent(m_impl->pending, false, *it, 0.0f);
            it = m_impl->held.erase(it);
        } else {
            ++it;
        }
    }
    float scaled = std::clamp(velocity, 0.0f, 1.0f);
    if (notes.size() > 4) scaled *= 4.0f / static_cast<float>(notes.size());
    for (int note : notes) {
        if (note < 0 || note > 127) continue;
        if (m_impl->held.count(note)) VstNoteEvent(m_impl->pending, false, note, 0.0f);
        VstNoteEvent(m_impl->pending, true, note, scaled);
        m_impl->held.insert(note);
    }
}

void Vst3Backend::AllNotesOff() {
    if (!m_impl->loaded.load()) return;
    std::lock_guard<std::mutex> lock(m_impl->evMutex);
    for (int note : m_impl->held) VstNoteEvent(m_impl->pending, false, note, 0.0f);
    m_impl->held.clear();
}

void Vst3Backend::Render(float* left, float* right, uint32_t frames, float) {
    Impl* im = m_impl.get();
    if (!im->loaded.load() || im->faulted.load() || frames == 0) return;
    VstRenderCtx ctx{ im, left, right, frames };
    if (!VstSehCall(&VstRenderThunk, &ctx)) {
        im->faulted.store(true);   // 以後は無音。出力バッファは呼び出し側で0初期化済みだが念のため消去する
        std::fill(left, left + frames, 0.0f);
        std::fill(right, right + frames, 0.0f);
    }
}

namespace {
struct VstRelease {
    FUnknown* p;
    ~VstRelease() { if (p) p->release(); }
};
} // namespace

bool Vst3HostSelfTest(std::wstring& detail) {
    auto fail = [&](const wchar_t* m) { detail = m; return false; };

    // IAttributeList: 型ごとの往復、型違い・未設定の拒否、文字列の切り詰め
    VstAttributeList* attrs = new VstAttributeList();
    VstRelease relAttrs{ attrs };
    int64 iv = 0;
    double fv = 0.0;
    if (attrs->setInt("i", 42) != kResultOk || attrs->getInt("i", iv) != kResultOk || iv != 42) return fail(L"IAttributeList: 整数の往復に失敗");
    if (attrs->getFloat("i", fv) == kResultOk) return fail(L"IAttributeList: 型違いの取得が成功してしまう");
    if (attrs->getInt("none", iv) == kResultOk) return fail(L"IAttributeList: 未設定キーの取得が成功してしまう");
    if (attrs->setFloat("f", 0.25) != kResultOk || attrs->getFloat("f", fv) != kResultOk || fv != 0.25) return fail(L"IAttributeList: 浮動小数点の往復に失敗");
    const Vst::TChar text[] = { 'A', 'B', 'C', 'D', 'E', 'F', 0 };
    Vst::TChar shortBuf[4] = {};
    if (attrs->setString("s", text) != kResultOk || attrs->getString("s", shortBuf, sizeof(shortBuf)) != kResultOk ||
        shortBuf[0] != 'A' || shortBuf[2] != 'C' || shortBuf[3] != 0) return fail(L"IAttributeList: 文字列の切り詰めに失敗");
    const uint8_t blob[3] = { 1, 2, 3 };
    const void* got = nullptr;
    uint32 gotSize = 0;
    if (attrs->setBinary("b", blob, sizeof(blob)) != kResultOk || attrs->getBinary("b", got, gotSize) != kResultOk ||
        gotSize != 3 || std::memcmp(got, blob, 3) != 0) return fail(L"IAttributeList: バイナリの往復に失敗");

    // ホストが IMessage / IAttributeList を生成できること (プラグインはこれでメッセージを送る)
    VstHostApp* host = new VstHostApp();
    VstRelease relHost{ host };
    auto create = [&](const FUID& iid, void** o) {
        char id[16];
        std::memcpy(id, iid.toTUID(), 16);
        return host->createInstance(id, id, o);
    };
    void* obj = nullptr;
    if (create(Vst::IMessage::iid, &obj) != kResultOk || !obj) return fail(L"IHostApplication: IMessage を生成できない");
    auto* msg = static_cast<Vst::IMessage*>(obj);
    VstRelease relMsg{ msg };
    msg->setMessageID("test");
    if (std::strcmp(msg->getMessageID(), "test") != 0 || !msg->getAttributes()) return fail(L"IMessage: ID または属性が不正");
    obj = nullptr;
    if (create(Vst::IAttributeList::iid, &obj) != kResultOk || !obj) return fail(L"IHostApplication: IAttributeList を生成できない");
    static_cast<FUnknown*>(obj)->release();
    obj = nullptr;
    if (create(Vst::IComponent::iid, &obj) == kResultOk) return fail(L"IHostApplication: 未対応の IID を受け付けてしまう");

    // performEdit → パラメータ変更キュー: 同一 ID は最新値のみ、取り出し後は空になる
    VstComponentHandler* handler = new VstComponentHandler();
    VstRelease relHandler{ handler };
    handler->performEdit(5, 0.2);
    handler->performEdit(5, 0.7);
    handler->performEdit(9, 0.1);
    VstParamChanges changes;
    handler->Drain(changes);
    if (changes.getParameterCount() != 2) return fail(L"パラメータ変更: 件数が 2 ではない");
    bool found5 = false;
    for (int32 i = 0; i < changes.getParameterCount(); ++i) {
        Vst::IParamValueQueue* q = changes.getParameterData(i);
        int32 off = -1;
        Vst::ParamValue val = 0.0;
        if (q && q->getParameterId() == 5 && q->getPointCount() == 1 && q->getPoint(0, off, val) == kResultOk && off == 0 && val == 0.7) found5 = true;
    }
    if (!found5) return fail(L"パラメータ変更: 同一 ID の最新値が残っていない");
    if (changes.getParameterData(2) != nullptr) return fail(L"パラメータ変更: 範囲外の添字が null ではない");
    changes.Clear();
    handler->Drain(changes);
    if (changes.getParameterCount() != 0) return fail(L"パラメータ変更: 取り出し後も残っている");

    // IBStream
    VstMemStream* stream = new VstMemStream();
    VstRelease relStream{ stream };
    char wbuf[4] = { 'a', 'b', 'c', 'd' };
    char rbuf[4] = {};
    int32 n = 0;
    int64 pos = -1;
    if (stream->write(wbuf, 4, &n) != kResultOk || n != 4 || stream->seek(0, IBStream::kIBSeekSet, &pos) != kResultOk || pos != 0 ||
        stream->read(rbuf, 4, &n) != kResultOk || n != 4 || std::memcmp(wbuf, rbuf, 4) != 0) return fail(L"IBStream: 書込と読出の往復に失敗");
    if (stream->read(rbuf, 4, &n) != kResultOk || n != 0) return fail(L"IBStream: 終端の読出が 0 バイトではない");
    if (stream->seek(-1, IBStream::kIBSeekSet, nullptr) == kResultOk) return fail(L"IBStream: 負の位置へのシークを受け付けてしまう");

    detail.clear();
    return true;
}

} // namespace clp
