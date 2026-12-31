#include "license_manager.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <iostream>
#include <map>
#include <string>

using namespace clp::lic;

extern int g_passCount;
extern int g_failCount;

#define LIC_ASSERT(cond, msg) \
    do { \
        if (!(cond)) { \
            std::cerr << "[FAIL] " << msg << " (" << __FILE__ << ":" << __LINE__ << ")\n"; \
            g_failCount++; \
        } else { \
            g_passCount++; \
        } \
    } while (0)

namespace {

struct LicTestKeyPair {
    BCRYPT_KEY_HANDLE handle = nullptr;
    BCRYPT_ALG_HANDLE alg = nullptr;
    PublicKey pub;
    LicTestKeyPair() {
        BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0);
        BCryptGenerateKeyPair(alg, &handle, 256, 0);
        BCryptFinalizeKeyPair(handle, 0);
        uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64] = {};
        ULONG got = 0;
        BCryptExportKey(handle, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob, sizeof(blob), &got, 0);
        memcpy(pub.x.data(), blob + sizeof(BCRYPT_ECCKEY_BLOB), 32);
        memcpy(pub.y.data(), blob + sizeof(BCRYPT_ECCKEY_BLOB) + 32, 32);
    }
    ~LicTestKeyPair() {
        if (handle) BCryptDestroyKey(handle);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
    LicTestKeyPair(const LicTestKeyPair&) = delete;
    LicTestKeyPair& operator=(const LicTestKeyPair&) = delete;

    std::string Issue(uint32_t serial, uint8_t edition = kEditionPaid) const {
        Payload p;
        p.version = kPayloadVersion;
        p.edition = edition;
        p.serial = serial;
        p.issuedDay = 2500;
        auto payload = EncodePayload(p);
        auto hash = Sha256(payload);
        std::vector<uint8_t> bytes(payload.begin(), payload.end());
        uint8_t sig[kSignatureSize] = {};
        ULONG sigLen = 0;
        BCryptSignHash(handle, nullptr, hash.data(), 32, sig, sizeof(sig), &sigLen, 0);
        bytes.insert(bytes.end(), sig, sig + sigLen);
        return Base32Encode(bytes);
    }
};

class LicMemoryStore final : public ILicenseStore {
public:
    std::map<int, std::string> data;
    std::optional<std::string> Read(int slot) override {
        auto it = data.find(slot);
        if (it == data.end()) return std::nullopt;
        return it->second;
    }
    void Write(int slot, const std::string& text) override { data[slot] = text; }
};

constexpr int64_t kLicDay = 86400;
constexpr int64_t kLicT0 = 1'800'000'000;

// コードの一覧に使うハッシュ (テスト中は文字列を保持する)
std::string LicPromoHash(const std::string& code) {
    return ToHex(Sha256({ reinterpret_cast<const uint8_t*>(code.data()), code.size() }));
}

void TestPromo(const PublicKey& pub, const std::string& paidKey) {
    const std::string hashA = LicPromoHash("AAAA2222BBBB");
    const std::string hashB = LicPromoHash("CCCC3333DDDD");
    const std::string hashOld = LicPromoHash("EEEE4444FFFF");
    int64_t now = kLicT0;
    auto clock = [&now]() { return now; };
    const uint16_t today = static_cast<uint16_t>((kLicT0 - 1'577'836'800) / kLicDay);
    const std::vector<PromoCode> codes = {
        { hashA, static_cast<uint16_t>(today + 100) },
        { hashB, static_cast<uint16_t>(today + 100) },
        { hashOld, static_cast<uint16_t>(today - 1) },
    };

    // 正規化
    LIC_ASSERT(NormalizePromoCode("CL-AAAA-2222-BBBB") == "AAAA2222BBBB", "promo with prefix");
    LIC_ASSERT(NormalizePromoCode(" cl-aaaa-2222-bbbb\n") == "AAAA2222BBBB", "promo lowercase/space");
    LIC_ASSERT(NormalizePromoCode("AAAA2222BBBB") == "AAAA2222BBBB", "promo without prefix");
    LIC_ASSERT(NormalizePromoCode("CL-AAAA-2222-BBB").empty(), "short promo rejected");
    LIC_ASSERT(NormalizePromoCode("").empty() && NormalizePromoCode(paidKey).empty(), "license key is not a promo code");

    LicMemoryStore store;
    {
        LicenseManager m(store, "machine-A", pub, {}, clock, codes);
        m.Load();
        LIC_ASSERT(store.data.empty(), "nothing written before redeem");
        LIC_ASSERT(m.RedeemPromo("abc") == PromoResult::BadFormat, "promo bad format");
        LIC_ASSERT(m.RedeemPromo("CL-ZZZZ-ZZZZ-ZZZZ") == PromoResult::Unknown, "promo unknown");
        LIC_ASSERT(m.RedeemPromo("CL-EEEE-4444-FFFF") == PromoResult::Expired, "promo past deadline");
        LIC_ASSERT(m.RedeemPromo("CL-AAAA-2222-BBBB") == PromoResult::Ok, "promo ok");
        LIC_ASSERT(m.GetEdition() == Edition::Promo && m.VstAllowed() && m.PromoDaysLeft() == 30, "promo active 30 days");
        LIC_ASSERT(m.RedeemPromo("CL-AAAA-2222-BBBB") == PromoResult::AlreadyUsed, "promo used once");
        LIC_ASSERT(store.data.count(0) == 0 && store.data.count(1) == 0, "trial records untouched");
    }
    now = kLicT0 + 10 * kLicDay;
    {
        LicenseManager m(store, "machine-A", pub, {}, clock, codes);
        m.Load();
        LIC_ASSERT(m.PromoDaysLeft() == 20, "promo persists");
        LIC_ASSERT(m.RedeemPromo("CL-CCCC-3333-DDDD") == PromoResult::Ok, "second code");
        LIC_ASSERT(m.PromoDaysLeft() == 30, "restarts from today without stacking");
    }
    now = kLicT0 + 40 * kLicDay;
    {
        LicenseManager m(store, "machine-A", pub, {}, clock, codes);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Free && m.PromoDaysLeft() == 0, "promo expired");
        LIC_ASSERT(m.RedeemPromo("CL-AAAA-2222-BBBB") == PromoResult::AlreadyUsed, "used after expiry");
    }

    // トライアル中・使用済みでも使える
    {
        LicMemoryStore s;
        now = kLicT0;
        LicenseManager m(s, "machine-A", pub, {}, clock, codes);
        m.Load();
        m.StartTrial();
        now = kLicT0 + 10 * kLicDay;
        LIC_ASSERT(m.RedeemPromo("CL-AAAA-2222-BBBB") == PromoResult::Ok, "promo during trial");
        LIC_ASSERT(m.GetEdition() == Edition::Promo && m.PromoDaysLeft() == 30, "promo longer than trial");
    }

    // 時計の巻き戻し、改ざん、欠損、別の PC
    {
        LicMemoryStore s;
        now = kLicT0;
        { LicenseManager m(s, "machine-A", pub, {}, clock, codes); m.Load(); m.RedeemPromo("CL-AAAA-2222-BBBB"); }
        const std::string good = s.data[ILicenseStore::kPromoSlot];
        s.data[ILicenseStore::kPromoSlot][7] = (good[7] == '9') ? '8' : '9';
        LicenseManager m(s, "machine-A", pub, {}, clock, codes);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Promo, "one tampered promo slot falls back");
        LIC_ASSERT(s.data[ILicenseStore::kPromoSlot] == good, "tampered promo slot healed");
        LicenseManager other(s, "machine-B", pub, {}, clock, codes);
        other.Load();
        LIC_ASSERT(other.GetEdition() == Edition::Free, "promo is machine-bound");
        now = kLicT0 + 5 * kLicDay;
        LIC_ASSERT(m.GetEdition() == Edition::Promo, "day 5 promo");
        now = kLicT0 + kLicDay;
        LIC_ASSERT(m.GetEdition() == Edition::Free, "rollback ends promo");
        now = kLicT0 + 6 * kLicDay;
        LicenseManager m2(s, "machine-A", pub, {}, clock, codes);
        m2.Load();
        LIC_ASSERT(m2.GetEdition() == Edition::Free, "rollback persisted");
        LIC_ASSERT(m2.RedeemPromo("CL-AAAA-2222-BBBB") == PromoResult::AlreadyUsed, "used list kept after rollback");
    }

    // 有料版には適用しない
    {
        LicMemoryStore s;
        now = kLicT0;
        LicenseManager m(s, "machine-A", pub, {}, clock, codes);
        m.Load();
        m.RegisterKey(paidKey);
        LIC_ASSERT(m.RedeemPromo("CL-AAAA-2222-BBBB") == PromoResult::AlreadyPaid, "paid needs no promo");
    }

    // 製品の一覧の行が正しい形式であること
    for (const PromoCode& c : ProductPromoCodes()) {
        LIC_ASSERT(c.sha256Hex.size() == 64 && c.lastDay > 0, "product promo entry");
    }
}

} // namespace

void TestLicense() {
    std::cout << "[TEST] License (key / trial / paid)\n";
    LicTestKeyPair kp;
    LicTestKeyPair other;

    // --- 正規化・エンコード ---
    std::string key = kp.Issue(12345);
    LIC_ASSERT(key.size() == kKeyChars, "key length 119");
    std::string pretty = FormatKey(key);
    LIC_ASSERT(pretty.size() == kKeyChars + (kKeyChars - 1) / 5, "hyphen grouping");
    LIC_ASSERT(NormalizeKey(pretty) == key, "normalize roundtrip");
    std::string lower = pretty;
    for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    LIC_ASSERT(NormalizeKey(" " + lower + "\n") == key, "normalize lowercase/space");
    LIC_ASSERT(NormalizeKey("ABC#") .empty(), "normalize rejects invalid char");

    // --- 検証 ---
    Payload out;
    LIC_ASSERT(VerifyKey(key, kp.pub, {}, out) == KeyResult::Ok, "valid key");
    LIC_ASSERT(out.serial == 12345 && out.edition == kEditionPaid, "payload decoded");
    LIC_ASSERT(VerifyKey(key, other.pub, {}, out) == KeyResult::BadSignature, "wrong public key");
    LIC_ASSERT(VerifyKey(key, PublicKey{}, {}, out) == KeyResult::BadSignature, "zero public key");
    LIC_ASSERT(VerifyKey(key.substr(1), kp.pub, {}, out) == KeyResult::BadFormat, "short key");
    std::string bad = key;
    bad[40] = (bad[40] == 'A') ? 'B' : 'A';
    LIC_ASSERT(VerifyKey(bad, kp.pub, {}, out) == KeyResult::BadSignature, "tampered key");
    std::string bad2 = key;
    bad2[2] = (bad2[2] == 'A') ? 'B' : 'A';   // ペイロード部の改ざん
    LIC_ASSERT(VerifyKey(bad2, kp.pub, {}, out) == KeyResult::BadSignature, "tampered payload");
    const uint32_t revoked[] = { 12345 };
    LIC_ASSERT(VerifyKey(key, kp.pub, revoked, out) == KeyResult::Revoked, "revoked serial");
    LIC_ASSERT(VerifyKey(kp.Issue(7, 9), kp.pub, {}, out) == KeyResult::BadPayload, "wrong edition");

    // --- トライアル ---
    int64_t now = kLicT0;
    auto clock = [&now]() { return now; };
    LicMemoryStore store;
    {
        LicenseManager m(store, "machine-A", kp.pub, {}, clock);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Free, "fresh is Free");
        LIC_ASSERT(m.TrialAvailable() && !m.VstAllowed(), "trial available, vst blocked");
        LIC_ASSERT(m.StartTrial(), "start trial");
        LIC_ASSERT(!m.StartTrial(), "cannot restart trial");
        LIC_ASSERT(m.GetEdition() == Edition::Trial && m.VstAllowed(), "trial active");
        LIC_ASSERT(m.TrialDaysLeft() == 30, "30 days left");
    }
    now = kLicT0 + 10 * kLicDay;
    {
        LicenseManager m(store, "machine-A", kp.pub, {}, clock);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Trial && m.TrialDaysLeft() == 20, "20 days left after reload");
    }
    now = kLicT0 + 10 * kLicDay - 1800;   // 許容幅内の巻き戻しは無視
    {
        LicenseManager m(store, "machine-A", kp.pub, {}, clock);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Trial, "small rollback tolerated");
    }
    now = kLicT0 + 30 * kLicDay;
    {
        LicenseManager m(store, "machine-A", kp.pub, {}, clock);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Free, "trial expired");
        LIC_ASSERT(!m.TrialAvailable() && m.TrialExpiredOrTampered() && !m.StartTrial(), "no second trial");
    }

    // --- 時計の巻き戻し ---
    {
        LicMemoryStore s2;
        now = kLicT0;
        LicenseManager m(s2, "machine-A", kp.pub, {}, clock);
        m.Load();
        m.StartTrial();
        now = kLicT0 + 5 * kLicDay;
        LIC_ASSERT(m.GetEdition() == Edition::Trial, "day 5 trial");
        now = kLicT0 + kLicDay;   // 4日巻き戻し
        LIC_ASSERT(m.GetEdition() == Edition::Free, "rollback invalidates trial");
        now = kLicT0 + 6 * kLicDay;
        LicenseManager m2(s2, "machine-A", kp.pub, {}, clock);
        m2.Load();
        LIC_ASSERT(m2.GetEdition() == Edition::Free, "tamper flag persisted");
    }

    // --- 保存先の改ざん・欠損 ---
    {
        LicMemoryStore s3;
        now = kLicT0;
        { LicenseManager m(s3, "machine-A", kp.pub, {}, clock); m.Load(); m.StartTrial(); }
        std::string good = s3.data[0];
        s3.data[0] = good;
        s3.data[0][6] = (s3.data[0][6] == '9') ? '8' : '9';   // 片方を改ざん
        LicenseManager m(s3, "machine-A", kp.pub, {}, clock);
        m.Load();
        LIC_ASSERT(m.GetEdition() == Edition::Trial, "one tampered slot falls back to the other");
        LIC_ASSERT(s3.data[0] == good, "tampered slot healed");
        s3.data.erase(1);
        LicenseManager m2(s3, "machine-A", kp.pub, {}, clock);
        m2.Load();
        LIC_ASSERT(m2.GetEdition() == Edition::Trial && s3.data.count(1) == 1, "missing slot restored");
        s3.data[0] = "garbage";
        s3.data[1] = "garbage";
        LicenseManager m3(s3, "machine-A", kp.pub, {}, clock);
        m3.Load();
        LIC_ASSERT(m3.GetEdition() == Edition::Free && !m3.TrialAvailable(), "all slots corrupt: trial consumed");
        // 別マシン (秘密値が異なる) へ状態をコピーしても無効
        LicMemoryStore s4;
        { LicenseManager a(s4, "machine-A", kp.pub, {}, clock); a.Load(); a.StartTrial(); }
        LicenseManager b(s4, "machine-B", kp.pub, {}, clock);
        b.Load();
        LIC_ASSERT(b.GetEdition() == Edition::Free && !b.TrialAvailable(), "state is machine-bound");
    }

    // --- 買い切りキー ---
    {
        LicMemoryStore s5;
        now = kLicT0;
        LicenseManager m(s5, "machine-A", kp.pub, {}, clock);
        m.Load();
        LIC_ASSERT(m.RegisterKey("not a key") == RegisterResult::BadFormat, "register bad format");
        LIC_ASSERT(m.RegisterKey(FormatKey(bad)) == RegisterResult::BadSignature, "register bad signature");
        LIC_ASSERT(m.RegisterKey(FormatKey(other.Issue(1))) == RegisterResult::BadSignature, "register foreign key");
        LIC_ASSERT(m.RegisterKey(lower) == RegisterResult::Ok, "register ok (lowercase)");
        LIC_ASSERT(m.GetEdition() == Edition::Paid && m.PaidSerial() == 12345, "paid");
        now = kLicT0 - 100 * kLicDay;   // Paid は時計に依存しない
        LicenseManager m2(s5, "machine-A", kp.pub, {}, clock);
        m2.Load();
        LIC_ASSERT(m2.GetEdition() == Edition::Paid, "paid persists regardless of clock");
        LicenseManager m3(s5, "machine-A", kp.pub, { 12345 }, clock);
        m3.Load();
        LIC_ASSERT(m3.GetEdition() == Edition::Free, "revoked key not honored on load");
        LicMemoryStore s6;
        LicenseManager nk(s6, "machine-A", PublicKey{}, {}, clock);
        nk.Load();
        LIC_ASSERT(nk.RegisterKey(key) == RegisterResult::NotConfigured, "public key not configured");
    }

    TestPromo(kp.pub, key);
}

#include "vst3_host.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>

void TestVst3Host() {
    std::cout << "[TEST] VST3 host (instrument-only, fault tolerant)\n";
    using namespace clp;

    // 未読込のバックエンドは何もせず安全に動く
    Vst3Backend be;
    LIC_ASSERT(!be.IsLoaded(), "backend starts unloaded");
    be.NoteOn(60);
    be.PlayChord({ 60, 64, 67 });
    be.AllNotesOff();
    float l[64] = {}, r[64] = {};
    be.Render(l, r, 64, 48000.0f);
    LIC_ASSERT(l[0] == 0.0f && r[0] == 0.0f, "unloaded render is silent");

    // 未読込のときは画面操作も何もしない
    LIC_ASSERT(!be.HasEditor() && !be.IsEditorOpen(), "no editor while unloaded");
    std::wstring edErr;
    LIC_ASSERT(!be.OpenEditor(nullptr, edErr) && !edErr.empty(), "open editor rejected while unloaded");
    be.CloseEditor();
    LIC_ASSERT(!be.IsEditorOpen(), "close editor is a no-op while unloaded");

    // ホスト側オブジェクト (IMessage / IAttributeList / パラメータ変更キュー / IBStream)
    std::wstring selfDetail;
    bool selfOk = Vst3HostSelfTest(selfDetail);
    if (!selfOk) std::wcout << L"  " << selfDetail << L"\n";
    LIC_ASSERT(selfOk, "host objects self test");

    // 存在しないパス・VST3 ではない DLL は拒否される
    Vst3PluginInfo bogus;
    bogus.path = LR"(C:\no\such\plugin.vst3)";
    std::wstring err;
    LIC_ASSERT(!be.Load(bogus, 48000.0f, err) && !err.empty(), "missing file rejected");
    bogus.path = LR"(C:\Windows\System32\kernel32.dll)";
    err.clear();
    LIC_ASSERT(!be.Load(bogus, 48000.0f, err) && !err.empty() && !be.IsLoaded(), "non-VST3 dll rejected");

    // 空フォルダの走査は空、既定フォルダの走査は例外なく完了する
    std::filesystem::path tmp = std::filesystem::temp_directory_path() / L"clp_vst3_empty_scan";
    std::filesystem::create_directories(tmp);
    LIC_ASSERT(ScanVst3Instruments({ tmp.wstring() }).empty(), "empty dir scan");
    std::filesystem::remove_all(tmp);
    (void)ScanVst3Instruments(DefaultVst3Dirs());
    LIC_ASSERT(true, "default dir scan completes");

    // 進捗の通知と中断: 空フォルダは total=0、中断済みなら対象があっても何も処理しない
    Vst3ScanControl ctl;
    std::filesystem::create_directories(tmp);
    (void)ScanVst3Instruments({ tmp.wstring() }, &ctl);
    LIC_ASSERT(ctl.total.load() == 0 && ctl.done.load() == 0, "scan progress on empty dir");
    {
        std::filesystem::create_directories(tmp / L"x.vst3dir");
        std::ofstream(tmp / L"fake.vst3") << "not a dll";
        Vst3ScanControl cancelled;
        cancelled.cancel.store(true);
        auto res = ScanVst3Instruments({ tmp.wstring() }, &cancelled);
        LIC_ASSERT(res.empty() && cancelled.done.load() == 0, "cancelled scan processes nothing");
        Vst3ScanControl normal;
        res = ScanVst3Instruments({ tmp.wstring() }, &normal);
        LIC_ASSERT(res.empty() && normal.total.load() == 1 && normal.done.load() == 1, "invalid module counted and skipped");
    }
    std::filesystem::remove_all(tmp);

    // 実機の統合テスト: 環境変数 CLP_VST3_TEST_DIR のフォルダにインストゥルメントがあれば、読込と発音を確認する
    wchar_t dir[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"CLP_VST3_TEST_DIR", dir, MAX_PATH) > 0) {
        auto found = ScanVst3Instruments({ dir });
        std::cout << "  scanned instruments: " << found.size() << "\n";
        for (const auto& p : found) {
            std::wcout << L"    " << p.name << L" / " << p.vendor << L"\n";
            Vst3Backend live;
            std::wstring e2;
            if (!live.Load(p, 48000.0f, e2)) {
                std::wcout << L"    load failed: " << e2 << L"\n";
                continue;
            }
            live.PlayChord({ 60, 64, 67, 71 });
            float peak = 0.0f;
            std::vector<float> bl(512), br(512);
            for (int blk = 0; blk < 200 && peak == 0.0f; ++blk) {
                std::fill(bl.begin(), bl.end(), 0.0f);
                std::fill(br.begin(), br.end(), 0.0f);
                live.Render(bl.data(), br.data(), 512, 48000.0f);
                for (float v : bl) peak = std::max(peak, std::fabs(v));
                Sleep(2);
            }
            std::wcout << L"    peak=" << peak << L" faulted=" << live.IsFaulted() << L"\n";
            LIC_ASSERT(!live.IsFaulted(), "plugin did not fault");

            // プラグイン画面: 開く → メッセージを回してレイアウトさせる → サイズを確認 → 閉じる (2 回繰り返して再オープンも確認)
            if (live.HasEditor()) {
                for (int round = 0; round < 2; ++round) {
                    std::wstring edE;
                    bool opened = live.OpenEditor(nullptr, edE);
                    if (!opened) std::wcout << L"    editor: " << edE << L"\n";
                    LIC_ASSERT(opened && live.IsEditorOpen(), "editor opens");
                    if (!opened) break;
                    ULONGLONG until = GetTickCount64() + 600;
                    while (GetTickCount64() < until) {
                        MSG m;
                        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
                        Sleep(5);
                    }
                    RECT rc{};
                    HWND w = FindWindowW(L"CLP_Vst3Editor", nullptr);
                    GetWindowRect(w, &rc);
                    std::wcout << L"    editor window: " << (rc.right - rc.left) << L"x" << (rc.bottom - rc.top) << L"\n";
                    LIC_ASSERT(w != nullptr && (rc.right - rc.left) > 100 && (rc.bottom - rc.top) > 100, "editor window has a plausible size");
                    live.CloseEditor();
                    LIC_ASSERT(!live.IsEditorOpen() && FindWindowW(L"CLP_Vst3Editor", nullptr) == nullptr, "editor closes");
                }
                LIC_ASSERT(!live.IsFaulted(), "plugin did not fault after editor use");
            }
            live.AllNotesOff();
            live.Unload();
            LIC_ASSERT(!live.IsLoaded(), "unloaded");
        }
    }
}
