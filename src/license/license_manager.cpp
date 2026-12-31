#include "license_manager.hpp"

#include <windows.h>
#include <algorithm>
#include <charconv>
#include <ctime>

namespace clp::lic {

namespace {

constexpr char kLicTag[] = "CLL1";
constexpr wchar_t kLicRegPath[] = L"Software\\ChordLaunch";
constexpr char kLicRegValue[] = "License";
constexpr size_t kLicMaxText = 1024;
constexpr char kPromoTag[] = "CLPR1";
constexpr char kPromoRegValue[] = "Promo";
constexpr size_t kPromoIdChars = 16;
constexpr size_t kPromoMaxUsed = 40;                      // 記録が kLicMaxText を超えない件数
constexpr int64_t kPromoEpoch2020 = 1'577'836'800;        // 2020-01-01 00:00 UTC
constexpr int64_t kPromoJstOffset = 9 * 60 * 60;          // 受付期限は日本時間で判定する

std::vector<std::string> LicSplit(const std::string& s) {
    std::vector<std::string> parts;
    size_t pos = 0;
    while (true) {
        size_t next = s.find('|', pos);
        if (next == std::string::npos) {
            parts.push_back(s.substr(pos));
            break;
        }
        parts.push_back(s.substr(pos, next - pos));
        pos = next + 1;
    }
    return parts;
}

bool LicParseInt(const std::string& s, int64_t& out) {
    if (s.empty()) return false;
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() && out >= 0;
}

std::wstring LicDataFilePath(bool createDir, const wchar_t* fileName) {
    wchar_t appData[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::wstring dir = std::wstring(appData) + L"\\ChordLaunch";
    if (createDir) CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\" + fileName;
}

class LicWin32Store final : public ILicenseStore {
public:
    std::optional<std::string> Read(int slot) override {
        if (slot == 0) return ReadRegistry(kLicRegValue);
        if (slot == 1) return ReadFile_(L"license.dat");
        if (slot == kPromoSlot) return ReadRegistry(kPromoRegValue);
        if (slot == kPromoSlot + 1) return ReadFile_(L"promo.dat");
        return std::nullopt;
    }
    void Write(int slot, const std::string& text) override {
        if (slot == 0) WriteRegistry(kLicRegValue, text);
        else if (slot == 1) WriteFile_(L"license.dat", text);
        else if (slot == kPromoSlot) WriteRegistry(kPromoRegValue, text);
        else if (slot == kPromoSlot + 1) WriteFile_(L"promo.dat", text);
    }

private:
    static std::optional<std::string> ReadRegistry(const char* valueName) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kLicRegPath, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return std::nullopt;
        char buf[kLicMaxText] = {};
        DWORD size = static_cast<DWORD>(sizeof(buf) - 1);
        DWORD type = 0;
        LONG rc = RegQueryValueExA(key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
        RegCloseKey(key);
        if (rc != ERROR_SUCCESS || type != REG_SZ) return std::nullopt;
        return std::string(buf);
    }
    static void WriteRegistry(const char* valueName, const std::string& text) {
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kLicRegPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
        RegSetValueExA(key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()),
                       static_cast<DWORD>(text.size() + 1));
        RegCloseKey(key);
    }
    static std::optional<std::string> ReadFile_(const wchar_t* fileName) {
        std::wstring path = LicDataFilePath(false, fileName);
        if (path.empty()) return std::nullopt;
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return std::nullopt;
        char buf[kLicMaxText] = {};
        DWORD got = 0;
        BOOL ok = ::ReadFile(h, buf, static_cast<DWORD>(sizeof(buf) - 1), &got, nullptr);
        CloseHandle(h);
        if (!ok) return std::nullopt;
        return std::string(buf, got);
    }
    static void WriteFile_(const wchar_t* fileName, const std::string& text) {
        std::wstring path = LicDataFilePath(true, fileName);
        if (path.empty()) return;
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        DWORD written = 0;
        ::WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        CloseHandle(h);
    }
};

} // namespace

std::unique_ptr<ILicenseStore> CreateWin32Store() {
    return std::make_unique<LicWin32Store>();
}

std::string QueryMachineSecret() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0,
                      KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
        char buf[128] = {};
        DWORD size = static_cast<DWORD>(sizeof(buf) - 1);
        DWORD type = 0;
        LONG rc = RegQueryValueExA(key, "MachineGuid", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
        RegCloseKey(key);
        if (rc == ERROR_SUCCESS && type == REG_SZ && buf[0] != '\0') return std::string(buf);
    }
    return "clp-fallback-machine";
}

int64_t SystemNowSeconds() {
    return static_cast<int64_t>(std::time(nullptr));
}

LicenseManager::LicenseManager(ILicenseStore& store, std::string machineSecret, PublicKey pub,
                               std::vector<uint32_t> revokedSerials, Clock now, std::vector<PromoCode> promoCodes)
    : m_store(store), m_secret(std::move(machineSecret)), m_pub(pub),
      m_revoked(std::move(revokedSerials)), m_now(std::move(now)), m_promoCodes(std::move(promoCodes)) {}

std::string LicenseManager::Serialize(const Record& r) const {
    std::string body = std::string(kLicTag) + "|" + std::to_string(r.trialStart) + "|" +
                       std::to_string(r.lastSeen) + "|" + (r.tampered ? "1" : "0") + "|" + r.key;
    std::string seed = "CLP-LICENSE-v1|" + m_secret;
    auto k = Sha256({ reinterpret_cast<const uint8_t*>(seed.data()), seed.size() });
    auto mac = HmacSha256(k, { reinterpret_cast<const uint8_t*>(body.data()), body.size() });
    return body + "|" + ToHex(mac);
}

LicenseManager::SlotState LicenseManager::Parse(const std::optional<std::string>& text, Record& out) const {
    if (!text) return SlotState::Missing;
    auto parts = LicSplit(*text);
    if (parts.size() != 6 || parts[0] != kLicTag) return SlotState::Invalid;
    Record r;
    int64_t tamp = 0;
    if (!LicParseInt(parts[1], r.trialStart) || !LicParseInt(parts[2], r.lastSeen) ||
        !LicParseInt(parts[3], tamp) || tamp > 1) return SlotState::Invalid;
    r.tampered = tamp == 1;
    r.key = parts[4];
    if (Serialize(r) != *text) return SlotState::Invalid;
    out = r;
    return SlotState::Valid;
}

void LicenseManager::Persist() {
    std::string text = Serialize(m_rec);
    for (int i = 0; i < ILicenseStore::kSlots; ++i) m_store.Write(i, text);
}

void LicenseManager::ApplyKey() {
    m_paid = false;
    m_paidSerial = 0;
    if (m_rec.key.empty()) return;
    Payload p;
    if (VerifyKey(m_rec.key, m_pub, m_revoked, p) == KeyResult::Ok) {
        m_paid = true;
        m_paidSerial = p.serial;
    }
}

void LicenseManager::Load() {
    Record recs[ILicenseStore::kSlots];
    SlotState st[ILicenseStore::kSlots];
    int valid = 0, invalid = 0;
    for (int i = 0; i < ILicenseStore::kSlots; ++i) {
        st[i] = Parse(m_store.Read(i), recs[i]);
        if (st[i] == SlotState::Valid) ++valid;
        else if (st[i] == SlotState::Invalid) ++invalid;
    }

    m_rec = Record{};
    if (valid > 0) {
        for (int i = 0; i < ILicenseStore::kSlots; ++i) {
            if (st[i] != SlotState::Valid) continue;
            const Record& r = recs[i];
            if (r.trialStart > 0 && (m_rec.trialStart == 0 || r.trialStart < m_rec.trialStart)) m_rec.trialStart = r.trialStart;
            m_rec.lastSeen = std::max(m_rec.lastSeen, r.lastSeen);
            m_rec.tampered = m_rec.tampered || r.tampered;
            if (m_rec.key.empty()) m_rec.key = r.key;
        }
    } else if (invalid > 0) {
        m_rec.tampered = true;   // 全保存先が破損・改ざん: トライアル使用済み扱い
    }
    ApplyKey();
    if (valid < ILicenseStore::kSlots && (valid > 0 || invalid > 0)) Persist();   // 欠損した保存先を復元
    LoadPromo();
}

void LicenseManager::Tick() {
    int64_t now = m_now();
    if (m_rec.trialStart > 0 && !m_rec.tampered && now + kClockToleranceSeconds < m_rec.lastSeen) {
        m_rec.tampered = true;   // 時計の巻き戻し
        Persist();
        return;
    }
    if (now > m_rec.lastSeen) {
        bool coarse = now - m_rec.lastSeen >= kClockToleranceSeconds;
        m_rec.lastSeen = now;
        if (coarse && m_rec.trialStart > 0) Persist();
    }
}

Edition LicenseManager::GetEdition() {
    if (m_paid) return Edition::Paid;
    Tick();
    TickPromo();
    const int64_t now = m_now();
    const int64_t trialEnd = (m_rec.trialStart > 0 && !m_rec.tampered) ? m_rec.trialStart + kTrialSeconds : 0;
    if (now < m_promo.end && m_promo.end >= trialEnd) return Edition::Promo;
    if (now < trialEnd) return Edition::Trial;
    return Edition::Free;
}

int LicenseManager::TrialDaysLeft() {
    if (GetEdition() != Edition::Trial) return 0;
    int64_t left = m_rec.trialStart + kTrialSeconds - m_now();
    return static_cast<int>((left + 86400 - 1) / 86400);
}

bool LicenseManager::TrialAvailable() const {
    return !m_paid && m_rec.trialStart == 0 && !m_rec.tampered;
}

bool LicenseManager::TrialExpiredOrTampered() const {
    return !m_paid && (m_rec.trialStart > 0 || m_rec.tampered);
}

bool LicenseManager::StartTrial() {
    if (!TrialAvailable()) return false;
    int64_t now = m_now();
    m_rec.trialStart = std::max<int64_t>(now, 1);
    m_rec.lastSeen = m_rec.trialStart;
    Persist();
    return true;
}

RegisterResult LicenseManager::RegisterKey(std::string_view raw) {
    std::string norm = NormalizeKey(raw);
    if (norm.size() != kKeyChars) return RegisterResult::BadFormat;
    bool configured = false;
    for (uint8_t b : m_pub.x) if (b != 0) configured = true;
    for (uint8_t b : m_pub.y) if (b != 0) configured = true;
    if (!configured) return RegisterResult::NotConfigured;

    Payload p;
    switch (VerifyKey(norm, m_pub, m_revoked, p)) {
    case KeyResult::Ok: break;
    case KeyResult::Revoked: return RegisterResult::Revoked;
    case KeyResult::BadFormat: return RegisterResult::BadFormat;
    default: return RegisterResult::BadSignature;
    }
    m_rec.key = norm;
    ApplyKey();
    Persist();
    return RegisterResult::Ok;
}

std::string LicenseManager::SerializePromo(const PromoRecord& r) const {
    std::string used;
    for (const auto& id : r.used) {
        if (!used.empty()) used.push_back(',');
        used += id;
    }
    std::string body = std::string(kPromoTag) + "|" + std::to_string(r.end) + "|" + std::to_string(r.lastSeen) + "|" + used;
    std::string seed = "CLP-PROMO-v1|" + m_secret;
    auto k = Sha256({ reinterpret_cast<const uint8_t*>(seed.data()), seed.size() });
    auto mac = HmacSha256(k, { reinterpret_cast<const uint8_t*>(body.data()), body.size() });
    return body + "|" + ToHex(mac);
}

bool LicenseManager::ParsePromo(const std::optional<std::string>& text, PromoRecord& out) const {
    if (!text) return false;
    auto parts = LicSplit(*text);
    if (parts.size() != 5 || parts[0] != kPromoTag) return false;
    PromoRecord r;
    if (!LicParseInt(parts[1], r.end) || !LicParseInt(parts[2], r.lastSeen)) return false;
    size_t pos = 0;
    while (pos < parts[3].size()) {
        size_t next = parts[3].find(',', pos);
        if (next == std::string::npos) next = parts[3].size();
        r.used.push_back(parts[3].substr(pos, next - pos));
        pos = next + 1;
    }
    if (SerializePromo(r) != *text) return false;   // 改ざん・別の PC の記録
    out = r;
    return true;
}

void LicenseManager::PersistPromo() {
    const std::string text = SerializePromo(m_promo);
    for (int i = 0; i < ILicenseStore::kSlots; ++i) m_store.Write(ILicenseStore::kPromoSlot + i, text);
}

void LicenseManager::LoadPromo() {
    m_promo = PromoRecord{};
    int valid = 0;
    for (int i = 0; i < ILicenseStore::kSlots; ++i) {
        PromoRecord r;
        if (!ParsePromo(m_store.Read(ILicenseStore::kPromoSlot + i), r)) continue;
        ++valid;
        m_promo.end = std::max(m_promo.end, r.end);
        m_promo.lastSeen = std::max(m_promo.lastSeen, r.lastSeen);
        for (const auto& id : r.used) {
            if (std::find(m_promo.used.begin(), m_promo.used.end(), id) == m_promo.used.end()) m_promo.used.push_back(id);
        }
    }
    if (valid > 0 && valid < ILicenseStore::kSlots) PersistPromo();   // 欠損した保存先を復元
}

void LicenseManager::TickPromo() {
    if (m_promo.end == 0) return;
    const int64_t now = m_now();
    if (now + kClockToleranceSeconds < m_promo.lastSeen) {
        m_promo.end = 0;   // 時計の巻き戻し: 期間を打ち切る (使用済みの記録は残す)
        PersistPromo();
        return;
    }
    if (now > m_promo.lastSeen) {
        const bool coarse = now - m_promo.lastSeen >= kClockToleranceSeconds;
        m_promo.lastSeen = now;
        if (coarse) PersistPromo();
    }
}

int LicenseManager::PromoDaysLeft() {
    if (GetEdition() != Edition::Promo) return 0;
    const int64_t left = m_promo.end - m_now();
    return static_cast<int>((left + 86400 - 1) / 86400);
}

PromoResult LicenseManager::RedeemPromo(std::string_view raw) {
    if (m_paid) return PromoResult::AlreadyPaid;
    const std::string norm = NormalizePromoCode(raw);
    if (norm.empty()) return PromoResult::BadFormat;
    const std::string hash = ToHex(Sha256({ reinterpret_cast<const uint8_t*>(norm.data()), norm.size() }));
    const PromoCode* code = nullptr;
    for (const auto& c : m_promoCodes) {
        if (c.sha256Hex == hash) { code = &c; break; }
    }
    if (!code) return PromoResult::Unknown;
    const std::string id = hash.substr(0, kPromoIdChars);
    if (std::find(m_promo.used.begin(), m_promo.used.end(), id) != m_promo.used.end()) return PromoResult::AlreadyUsed;
    const int64_t now = m_now();
    if ((now + kPromoJstOffset - kPromoEpoch2020) / 86400 > code->lastDay) return PromoResult::Expired;

    TickPromo();
    m_promo.end = std::max(m_promo.end, now + kPromoSeconds);
    m_promo.lastSeen = std::max<int64_t>(now, 1);
    m_promo.used.push_back(id);
    if (m_promo.used.size() > kPromoMaxUsed) m_promo.used.erase(m_promo.used.begin());
    PersistPromo();
    return PromoResult::Ok;
}

} // namespace clp::lic
