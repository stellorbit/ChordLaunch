#pragma once
// エディション管理: Free / Trial(30日) / Promo(コードで30日) / Paid(買い切り)。すべてオフラインで判定する。
// 状態はマシン固有値から導出した鍵の HMAC-SHA256 付きで、レジストリとファイルの2か所へ保存する。
#include "license_key.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace clp::lic {

enum class Edition { Free, Trial, Paid, Promo };
enum class PromoResult { Ok, BadFormat, Unknown, Expired, AlreadyUsed, AlreadyPaid };
enum class RegisterResult { Ok, BadFormat, BadSignature, Revoked, NotConfigured };

constexpr int64_t kTrialSeconds = 30LL * 24 * 60 * 60;
constexpr int64_t kPromoSeconds = 30LL * 24 * 60 * 60;
constexpr int64_t kClockToleranceSeconds = 60LL * 60;   // 時計の巻き戻しとみなさない許容幅

// 保存先の抽象 (テストではメモリ実装に差し替える)
class ILicenseStore {
public:
    static constexpr int kSlots = 2;
    // プロモーションの記録は別の場所に持つ (slot kPromoSlot から kSlots 個)。旧版の記録形式は変えない
    static constexpr int kPromoSlot = 2;
    virtual ~ILicenseStore() = default;
    virtual std::optional<std::string> Read(int slot) = 0;
    virtual void Write(int slot, const std::string& text) = 0;
};

// slot0 = HKCU\Software\ChordLaunch\License、slot1 = %APPDATA%\ChordLaunch\license.dat
// slot2 = 同じキーの Promo、slot3 = %APPDATA%\ChordLaunch\promo.dat
std::unique_ptr<ILicenseStore> CreateWin32Store();
std::string QueryMachineSecret();
int64_t SystemNowSeconds();

class LicenseManager {
public:
    using Clock = std::function<int64_t()>;

    LicenseManager(ILicenseStore& store, std::string machineSecret, PublicKey pub,
                   std::vector<uint32_t> revokedSerials, Clock now, std::vector<PromoCode> promoCodes = {});

    void Load();

    Edition GetEdition();                 // 時計の巻き戻しを検査してから判定する
    bool VstAllowed() { return GetEdition() != Edition::Free; }
    int TrialDaysLeft();                  // Trial 以外は 0
    bool TrialAvailable() const;          // 未使用かつ改ざん未検知
    bool TrialExpiredOrTampered() const;  // 過去にトライアルを使用済み
    bool StartTrial();
    int PromoDaysLeft();                  // Promo 以外は 0
    // 成功すると「今から30日」と現在の期限の長い方まで有効になる
    PromoResult RedeemPromo(std::string_view raw);
    RegisterResult RegisterKey(std::string_view raw);
    uint32_t PaidSerial() const { return m_paidSerial; }

private:
    struct Record {
        int64_t trialStart = 0;
        int64_t lastSeen = 0;
        bool tampered = false;
        std::string key;
    };
    enum class SlotState { Missing, Invalid, Valid };
    struct PromoRecord {
        int64_t end = 0;
        int64_t lastSeen = 0;
        std::vector<std::string> used;    // 使用済みコードの識別子 (ハッシュの先頭16文字)
    };

    std::string Serialize(const Record& r) const;
    SlotState Parse(const std::optional<std::string>& text, Record& out) const;
    void Persist();
    void Tick();
    void ApplyKey();
    std::string SerializePromo(const PromoRecord& r) const;
    bool ParsePromo(const std::optional<std::string>& text, PromoRecord& out) const;
    void PersistPromo();
    void LoadPromo();
    void TickPromo();

    ILicenseStore& m_store;
    std::string m_secret;
    PublicKey m_pub;
    std::vector<uint32_t> m_revoked;
    Clock m_now;
    Record m_rec;
    std::vector<PromoCode> m_promoCodes;
    PromoRecord m_promo;
    bool m_paid = false;
    uint32_t m_paidSerial = 0;
};

} // namespace clp::lic
