#pragma once
// ライセンスキー: ECDSA P-256 署名付きの買い切りキー (オフライン検証)。
// 形式: Crockford Base32( ペイロード10B || 署名64B ) = 119文字、5文字ごとにハイフン区切り。
// 署名は SHA-256(ペイロード) に対する r||s (IEEE P1363)。秘密鍵は配布物に含めない。
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace clp::lic {

constexpr size_t kPayloadSize = 10;
constexpr size_t kSignatureSize = 64;
constexpr size_t kKeyBytes = kPayloadSize + kSignatureSize;      // 74
constexpr size_t kKeyChars = (kKeyBytes * 8 + 4) / 5;            // 119

constexpr uint8_t kPayloadVersion = 1;
constexpr uint8_t kEditionPaid = 1;

struct PublicKey {
    std::array<uint8_t, 32> x{};
    std::array<uint8_t, 32> y{};
};

struct Payload {
    uint8_t version = 0;
    uint8_t edition = 0;
    uint32_t serial = 0;
    uint16_t issuedDay = 0;   // 2020-01-01 からの日数
};

enum class KeyResult { Ok, BadFormat, BadSignature, BadPayload, Revoked };

// 入力を正規化する (大文字化、ハイフン・空白除去、O→0、I/L→1)。使用できない文字を含む場合は空文字列。
std::string NormalizeKey(std::string_view raw);
// 正規化済みキーを5文字ごとのハイフン区切りへ整形する。
std::string FormatKey(std::string_view normalized);

std::string Base32Encode(std::span<const uint8_t> data);
std::optional<std::vector<uint8_t>> Base32Decode(std::string_view normalized, size_t expectedBytes);

std::array<uint8_t, kPayloadSize> EncodePayload(const Payload& p);
std::optional<Payload> DecodePayload(std::span<const uint8_t> bytes);

// 正規化済みキーを検証する。公開鍵と失効シリアル表は呼び出し側が与える。
KeyResult VerifyKey(std::string_view normalized, const PublicKey& pub,
                    std::span<const uint32_t> revokedSerials, Payload& out);

// 製品に埋め込まれた公開鍵 (未設定のとき ProductKeyConfigured() は false)。
const PublicKey& ProductPublicKey();
bool ProductKeyConfigured();
std::span<const uint32_t> RevokedSerials();

// プロモーションコード: CL-XXXX-XXXX-XXXX (ランダムな12文字)。アプリには SHA-256 と受付期限だけを持つ。
constexpr size_t kPromoChars = 12;

struct PromoCode {
    std::string_view sha256Hex;  // 正規化済み12文字の SHA-256 (小文字16進)
    uint16_t lastDay = 0;        // 受付期限。2020-01-01 からの日数で、この日まで受け付ける (日本時間)
};

// 入力を正規化して12文字を返す (先頭の CL は省略可)。形式が違えば空文字列。
std::string NormalizePromoCode(std::string_view raw);
// 製品に埋め込まれたコードの一覧 (追加は scripts\New-PromoCode.ps1)。
std::span<const PromoCode> ProductPromoCodes();

// 暗号ヘルパ (CNG)
std::array<uint8_t, 32> Sha256(std::span<const uint8_t> data);
std::array<uint8_t, 32> HmacSha256(std::span<const uint8_t> key, std::span<const uint8_t> data);
std::string ToHex(std::span<const uint8_t> data);

} // namespace clp::lic
