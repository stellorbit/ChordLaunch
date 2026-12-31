#include "app_window_internal.hpp"

namespace clp {

namespace {

constexpr wchar_t kLicVstRegPath[] = L"Software\\ChordLaunch\\Vst3";

std::wstring LicRegString(const wchar_t* name) {
    wchar_t buf[2048] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_CURRENT_USER, kLicVstRegPath, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
    return buf;
}

// 長さ不定の文字列 (スキャン結果の保存など)
std::wstring LicRegStringLarge(const wchar_t* name) {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kLicVstRegPath, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size < sizeof(wchar_t)) return {};
    if (size > 4u * 1024u * 1024u) return {};   // 異常に大きい値は読まない
    std::vector<wchar_t> buf(size / sizeof(wchar_t) + 1, L'\0');
    DWORD got = size;
    if (RegGetValueW(HKEY_CURRENT_USER, kLicVstRegPath, name, RRF_RT_REG_SZ, nullptr, buf.data(), &got) != ERROR_SUCCESS) return {};
    return buf.data();
}

std::wstring LicCacheField(std::wstring s) {
    for (auto& c : s) { if (c == L'\t' || c == L'\n' || c == L'\r') c = L' '; }
    return s;
}

std::vector<std::wstring> LicSplit(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t next = s.find(sep, pos);
        out.push_back(s.substr(pos, next == std::wstring::npos ? std::wstring::npos : next - pos));
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }
    return out;
}

DWORD LicRegDword(const wchar_t* name, DWORD def) {
    DWORD v = 0;
    DWORD size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, kLicVstRegPath, name, RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS) return def;
    return v;
}

void LicRegSetString(HKEY key, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

std::wstring LicBytesToHex(const std::array<uint8_t, 16>& b) {
    static const wchar_t kHex[] = L"0123456789abcdef";
    std::wstring s;
    for (uint8_t v : b) { s.push_back(kHex[v >> 4]); s.push_back(kHex[v & 15]); }
    return s;
}

bool LicHexToBytes(const std::wstring& s, std::array<uint8_t, 16>& out) {
    if (s.size() != 32) return false;
    for (size_t i = 0; i < 16; ++i) {
        uint8_t v = 0;
        for (size_t k = 0; k < 2; ++k) {
            wchar_t c = s[i * 2 + k];
            int d = (c >= L'0' && c <= L'9') ? c - L'0' : (c >= L'a' && c <= L'f') ? c - L'a' + 10 : (c >= L'A' && c <= L'F') ? c - L'A' + 10 : -1;
            if (d < 0) return false;
            v = static_cast<uint8_t>((v << 4) | d);
        }
        out[i] = v;
    }
    return true;
}

} // namespace

void AppWindow::InitLicenseAndVst() {
    m_licStore = lic::CreateWin32Store();
    auto revoked = lic::RevokedSerials();
    m_license = std::make_unique<lic::LicenseManager>(
        *m_licStore, lic::QueryMachineSecret(), lic::ProductPublicKey(),
        std::vector<uint32_t>(revoked.begin(), revoked.end()), &lic::SystemNowSeconds,
        std::vector<lic::PromoCode>(lic::ProductPromoCodes().begin(), lic::ProductPromoCodes().end()));
    m_license->Load();
    LoadVstSettings();

    // 前回 VST3 音源を使っていた場合のみ、権利がある間は自動で読み込む (失敗時は内蔵シンセのまま)
    if (m_vstResumeOnStart && m_vstSavedValid && m_license->VstAllowed()) {
        std::wstring err;
        if (!ActivateVst(m_vstSaved, err)) {
            SetStatusMessage(std::wstring(TR(L"VST3 音源を読み込めませんでした: ", L"Failed to load VST3 instrument: ")) + err);
        }
    }
}

void AppWindow::ShutdownVst() {
    CancelVstScan();                       // スキャンスレッドの終了を待つ
    m_synth.SetExternalSource(nullptr);   // オーディオスレッドが Render を抜けたことを保証してから解放する
    m_vst.Unload();
    m_useVst = false;
}

bool AppWindow::ActivateVst(const Vst3PluginInfo& info, std::wstring& error) {
    if (!m_license || !m_license->VstAllowed()) {
        error = TR(L"VST3 音源は有料版（買い切り）、30日トライアル、プロモーションコードで利用できます。", L"VST3 instruments require a paid license, the 30-day trial, or a promo code.");
        return false;
    }
    m_synth.SetExternalSource(nullptr);
    m_synth.AllNotesOff();
    m_useVst = false;
    if (!m_vst.Load(info, m_synth.GetSampleRate(), error)) {
        return false;
    }
    m_synth.SetExternalSource(&m_vst);
    m_useVst = true;
    m_vstSaved = info;
    m_vstSavedValid = true;
    m_vstResumeOnStart = true;
    SaveVstSettings();
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
    return true;
}

void AppWindow::DeactivateVst() {
    m_synth.SetExternalSource(nullptr);
    if (m_vst.IsLoaded()) m_vst.AllNotesOff();
    m_vst.Unload();
    m_useVst = false;
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
}

ISynthBackend& AppWindow::ActiveBackend() {
    if (m_useVst) {
        bool allowed = m_license && m_license->VstAllowed();
        if (!allowed || !m_vst.IsLoaded() || m_vst.IsFaulted()) {
            bool faulted = m_vst.IsFaulted();
            DeactivateVst();
            if (faulted) {
                m_vstResumeOnStart = false;   // 異常終了したプラグインは次回起動で自動読込しない
                SaveVstSettings();
                SetStatusMessage(TR(L"VST3 音源が異常終了したため、内蔵シンセへ切り替えました。", L"The VST3 instrument crashed. Switched to the built-in synth."));
            } else if (!allowed) {
                SetStatusMessage(TR(L"ライセンスの有効期間が終了したため、内蔵シンセへ切り替えました。", L"The license is no longer valid. Switched to the built-in synth."));
            }
        }
    }
    if (m_useVst) return m_vst;
    return m_synth;
}

void AppWindow::PlayOnActiveBackend(const std::vector<int>& notes) {
    ActiveBackend().PlayChord(notes);
}

void AppWindow::StopAllSound() {
    m_synth.AllNotesOff();
    if (m_vst.IsLoaded()) m_vst.AllNotesOff();
}

std::wstring AppWindow::VstActiveName() const {
    return m_vst.Name(); // 長い名前は描画側で末尾を「…」にする
}

void AppWindow::LoadVstSettings() {
    m_vstResumeOnStart = LicRegDword(L"UseVst", 0) != 0;
    m_vstSaved.path = LicRegString(L"PluginPath");
    m_vstSaved.name = LicRegString(L"PluginName");
    m_vstSaved.vendor = LicRegString(L"PluginVendor");
    m_vstSavedValid = !m_vstSaved.path.empty() && LicHexToBytes(LicRegString(L"PluginClassId"), m_vstSaved.classId);

    m_vstExtraDirs.clear();
    std::wstring dirs = LicRegString(L"ExtraDirs");
    size_t pos = 0;
    while (pos <= dirs.size() && !dirs.empty()) {
        size_t next = dirs.find(L'|', pos);
        std::wstring d = dirs.substr(pos, next == std::wstring::npos ? std::wstring::npos : next - pos);
        if (!d.empty()) m_vstExtraDirs.push_back(d);
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }

    // 前回のスキャン結果 (行: path \t name \t vendor \t classId)。音色メニューに並べるために使う
    m_vstPlugins.clear();
    for (const std::wstring& line : LicSplit(LicRegStringLarge(L"ScanCache"), L'\n')) {
        std::vector<std::wstring> f = LicSplit(line, L'\t');
        Vst3PluginInfo p;
        if (f.size() != 4 || f[0].empty() || !LicHexToBytes(f[3], p.classId)) continue;
        p.path = f[0];
        p.name = f[1];
        p.vendor = f[2];
        m_vstPlugins.push_back(std::move(p));
    }
    // 前回選択したプラグインが一覧に無ければ加える (未スキャンでもメニューから選べるようにする)
    if (m_vstSavedValid) {
        bool has = false;
        for (const auto& p : m_vstPlugins) {
            if (p.path == m_vstSaved.path && p.classId == m_vstSaved.classId) { has = true; break; }
        }
        if (!has) m_vstPlugins.push_back(m_vstSaved);
    }
}

void AppWindow::SaveVstSettings() {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kLicVstRegPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
    DWORD use = m_vstResumeOnStart ? 1 : 0;
    RegSetValueExW(key, L"UseVst", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&use), sizeof(use));
    if (m_vstSavedValid) {
        LicRegSetString(key, L"PluginPath", m_vstSaved.path);
        LicRegSetString(key, L"PluginName", m_vstSaved.name);
        LicRegSetString(key, L"PluginVendor", m_vstSaved.vendor);
        LicRegSetString(key, L"PluginClassId", LicBytesToHex(m_vstSaved.classId));
    }
    std::wstring dirs;
    for (size_t i = 0; i < m_vstExtraDirs.size(); ++i) {
        if (i > 0) dirs.push_back(L'|');
        dirs += m_vstExtraDirs[i];
    }
    LicRegSetString(key, L"ExtraDirs", dirs);
    std::wstring cache;
    for (const auto& p : m_vstPlugins) {
        if (!cache.empty()) cache.push_back(L'\n');
        cache += LicCacheField(p.path) + L'\t' + LicCacheField(p.name) + L'\t' + LicCacheField(p.vendor) + L'\t' + LicBytesToHex(p.classId);
    }
    LicRegSetString(key, L"ScanCache", cache);
    RegCloseKey(key);
}

} // namespace clp
