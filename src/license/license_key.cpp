#include "license_key.hpp"

#include <windows.h>
#include <bcrypt.h>

namespace clp::lic {

namespace {

constexpr char kLicAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

int LicDecodeChar(char c) {
    for (int i = 0; i < 32; ++i) {
        if (kLicAlphabet[i] == c) return i;
    }
    return -1;
}

} // namespace

std::string NormalizeKey(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == '-' || c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        if (LicDecodeChar(c) < 0) return {};
        out.push_back(c);
    }
    return out;
}

std::string FormatKey(std::string_view normalized) {
    std::string out;
    out.reserve(normalized.size() + normalized.size() / 5);
    for (size_t i = 0; i < normalized.size(); ++i) {
        if (i > 0 && i % 5 == 0) out.push_back('-');
        out.push_back(normalized[i]);
    }
    return out;
}

std::string NormalizePromoCode(std::string_view raw) {
    std::string norm = NormalizeKey(raw);
    // 先頭の "CL" は正規化で "C1" になる
    if (norm.size() == kPromoChars + 2 && norm.compare(0, 2, "C1") == 0) norm.erase(0, 2);
    if (norm.size() != kPromoChars) return {};
    return norm;
}

std::span<const PromoCode> ProductPromoCodes() {
    // scripts\New-PromoCode.ps1 が出力する行をここへ追加する (コードの平文は置かない)
    static constexpr PromoCode kCodes[] = {
        { "83006137fe766264e7947b6927576d73956e5a40ab469ba861cd99ba21f06bc0", 2646 },  // 受付期限 2027-03-31
    };
    return kCodes;
}

std::string Base32Encode(std::span<const uint8_t> data) {
    std::string out;
    uint32_t buffer = 0;
    int bits = 0;
    for (uint8_t b : data) {
        buffer = (buffer << 8) | b;
        bits += 8;
        while (bits >= 5) {
            out.push_back(kLicAlphabet[(buffer >> (bits - 5)) & 31]);
            bits -= 5;
        }
        buffer &= (1u << bits) - 1u;
    }
    if (bits > 0) {
        out.push_back(kLicAlphabet[(buffer << (5 - bits)) & 31]);
    }
    return out;
}

std::optional<std::vector<uint8_t>> Base32Decode(std::string_view normalized, size_t expectedBytes) {
    if (normalized.size() != (expectedBytes * 8 + 4) / 5) return std::nullopt;
    std::vector<uint8_t> out;
    out.reserve(expectedBytes);
    uint32_t buffer = 0;
    int bits = 0;
    for (char c : normalized) {
        int v = LicDecodeChar(c);
        if (v < 0) return std::nullopt;
        buffer = (buffer << 5) | static_cast<uint32_t>(v);
        bits += 5;
        if (bits >= 8) {
            out.push_back(static_cast<uint8_t>((buffer >> (bits - 8)) & 0xFF));
            bits -= 8;
            buffer &= (1u << bits) - 1u;
        }
    }
    if (out.size() != expectedBytes) return std::nullopt;
    if (buffer != 0) return std::nullopt;   // 余りビットは0でなければならない
    return out;
}

std::array<uint8_t, kPayloadSize> EncodePayload(const Payload& p) {
    return {
        'C', 'L', p.version, p.edition,
        static_cast<uint8_t>(p.serial >> 24), static_cast<uint8_t>(p.serial >> 16),
        static_cast<uint8_t>(p.serial >> 8), static_cast<uint8_t>(p.serial),
        static_cast<uint8_t>(p.issuedDay >> 8), static_cast<uint8_t>(p.issuedDay)
    };
}

std::optional<Payload> DecodePayload(std::span<const uint8_t> b) {
    if (b.size() != kPayloadSize || b[0] != 'C' || b[1] != 'L') return std::nullopt;
    Payload p;
    p.version = b[2];
    p.edition = b[3];
    p.serial = (static_cast<uint32_t>(b[4]) << 24) | (static_cast<uint32_t>(b[5]) << 16) |
               (static_cast<uint32_t>(b[6]) << 8) | static_cast<uint32_t>(b[7]);
    p.issuedDay = static_cast<uint16_t>((b[8] << 8) | b[9]);
    return p;
}

std::array<uint8_t, 32> Sha256(std::span<const uint8_t> data) {
    std::array<uint8_t, 32> out{};
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) return out;
    BCryptHash(alg, nullptr, 0, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()),
               out.data(), static_cast<ULONG>(out.size()));
    BCryptCloseAlgorithmProvider(alg, 0);
    return out;
}

std::array<uint8_t, 32> HmacSha256(std::span<const uint8_t> key, std::span<const uint8_t> data) {
    std::array<uint8_t, 32> out{};
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                                    BCRYPT_ALG_HANDLE_HMAC_FLAG))) return out;
    BCryptHash(alg, const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()),
               const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()),
               out.data(), static_cast<ULONG>(out.size()));
    BCryptCloseAlgorithmProvider(alg, 0);
    return out;
}

std::string ToHex(std::span<const uint8_t> data) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (uint8_t b : data) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 15]);
    }
    return out;
}

KeyResult VerifyKey(std::string_view normalized, const PublicKey& pub,
                    std::span<const uint32_t> revokedSerials, Payload& out) {
    auto bytes = Base32Decode(normalized, kKeyBytes);
    if (!bytes) return KeyResult::BadFormat;

    std::span<const uint8_t> payloadBytes(bytes->data(), kPayloadSize);
    std::span<const uint8_t> sig(bytes->data() + kPayloadSize, kSignatureSize);

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0))) {
        return KeyResult::BadSignature;
    }

    std::array<uint8_t, sizeof(BCRYPT_ECCKEY_BLOB) + 64> blob{};
    BCRYPT_ECCKEY_BLOB hdr{ BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32 };
    memcpy(blob.data(), &hdr, sizeof(hdr));
    memcpy(blob.data() + sizeof(hdr), pub.x.data(), 32);
    memcpy(blob.data() + sizeof(hdr) + 32, pub.y.data(), 32);

    BCRYPT_KEY_HANDLE key = nullptr;
    bool verified = false;
    if (BCRYPT_SUCCESS(BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
                                           blob.data(), static_cast<ULONG>(blob.size()), 0))) {
        auto hash = Sha256(payloadBytes);
        verified = BCRYPT_SUCCESS(BCryptVerifySignature(key, nullptr, hash.data(),
                                                        static_cast<ULONG>(hash.size()),
                                                        const_cast<PUCHAR>(sig.data()),
                                                        static_cast<ULONG>(sig.size()), 0));
        BCryptDestroyKey(key);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!verified) return KeyResult::BadSignature;

    auto payload = DecodePayload(payloadBytes);
    if (!payload || payload->version != kPayloadVersion || payload->edition != kEditionPaid) {
        return KeyResult::BadPayload;
    }
    for (uint32_t s : revokedSerials) {
        if (s == payload->serial) return KeyResult::Revoked;
    }
    out = *payload;
    return KeyResult::Ok;
}

const PublicKey& ProductPublicKey() {
    // scripts\New-LicenseKey.ps1 -NewKeyPair で作った鍵ペアの公開鍵 (秘密鍵はリポジトリ外)。
    static const PublicKey kKey{
        { 0xFE, 0xFA, 0x18, 0x7E, 0xCF, 0xFA, 0xB8, 0x2E, 0x36, 0xB0, 0xD0, 0xD6, 0x36, 0x27, 0x3B, 0x76, 0x6F, 0x2E, 0x65, 0xDC, 0x7D, 0x4E, 0x35, 0xA1, 0x31, 0x45, 0x56, 0x80, 0xCB, 0x17, 0xA5, 0x01 },
        { 0x6D, 0x77, 0x31, 0x2B, 0xC0, 0x61, 0x1B, 0x7B, 0x32, 0xF7, 0x94, 0xC1, 0x83, 0x65, 0x64, 0x07, 0xFA, 0xB0, 0x4B, 0x6B, 0xD0, 0xEA, 0xDC, 0xAB, 0x3F, 0xD7, 0x0E, 0xB3, 0xB5, 0x01, 0x78, 0x11 }
    };
    return kKey;
}

bool ProductKeyConfigured() {
    const PublicKey& k = ProductPublicKey();
    for (uint8_t b : k.x) if (b != 0) return true;
    for (uint8_t b : k.y) if (b != 0) return true;
    return false;
}

std::span<const uint32_t> RevokedSerials() {
    return {};
}

} // namespace clp::lic
