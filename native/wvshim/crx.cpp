// CRX3 verification of a Chrome Web Store package: Chromium's rules (components/crx_file's
// crx_verifier.cc and id_util.cc) with the goodnet rules on top: the Web Store publisher proof
// is always required, and the declared ID must be the one asked for.
//
// The verifier touches no WebView2 object, no file and no network, so it runs on any thread.
#define WVSHIM_BUILD
#define NOMINMAX
#include "wvshim.h"
#include "crx.h"

#include <windows.h>
#include <bcrypt.h>

#include <cstring>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

static_assert(static_cast<int32_t>(crx::Reason::Ok) == WV_CRX_OK, "reason codes");
static_assert(static_cast<int32_t>(crx::Reason::NotCrx) == WV_CRX_NOT_CRX, "reason codes");
static_assert(static_cast<int32_t>(crx::Reason::Changed) == WV_CRX_CHANGED, "reason codes");
static_assert(static_cast<int32_t>(crx::Reason::OtherExtension) == WV_CRX_OTHER_EXTENSION, "reason codes");
static_assert(static_cast<int32_t>(crx::Reason::NotSigned) == WV_CRX_NOT_SIGNED, "reason codes");

namespace crx {
namespace {

constexpr size_t kMaxHeader = 65536;
constexpr size_t kMaxProofs = 16;
constexpr ULONG kChunk = 1u << 30;
constexpr char kSignContext[] = "CRX3 SignedData";  // with its null: the context is 16 bytes

// The Web Store's publisher key (Chromium's kPublisherKeyHash): the SHA-256 of its SPKI.
constexpr char kWebStorePublisherHash[] =
    "61f7f2a6bfcf74cd0bc1fe2497cc9b04254c658f79f2145392867ea8366367cf";

#ifdef WVSHIM_TEST
std::string g_publisher_hash = kWebStorePublisherHash;
std::mutex g_mutex;  // guards g_publisher_hash and the test keys
#endif

std::string AcceptedPublisherHash() {
#ifdef WVSHIM_TEST
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_publisher_hash;
#else
    return kWebStorePublisherHash;
#endif
}

const uint8_t kEocd[] = {'P', 'K', 5, 6};
const uint8_t kEocd64[] = {'P', 'K', 6, 7};
const uint8_t kEocd64Record[] = {'P', 'K', 6, 6};
const uint8_t kLocalHeader[] = {'P', 'K', 3, 4};

// DER contents of the OIDs and curves this verifier accepts.
const uint8_t kOidRsa[] = {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x01, 0x01};
const uint8_t kOidEcPublic[] = {0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01};
const uint8_t kOidP256[] = {0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07};
#ifdef WVSHIM_TEST
const uint8_t kOidP384[] = {0x2B, 0x81, 0x04, 0x00, 0x22};
#endif

void CloseAlg(BCRYPT_ALG_HANDLE h) { BCryptCloseAlgorithmProvider(h, 0); }
void CloseKey(BCRYPT_KEY_HANDLE h) { BCryptDestroyKey(h); }
void CloseHash(BCRYPT_HASH_HANDLE h) { BCryptDestroyHash(h); }

// A CNG handle, closed when it goes out of scope.
template <typename H, void (*Close)(H)>
class Owned {
public:
    Owned() = default;
    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;
    ~Owned() { Reset(); }
    H get() const { return h_; }
    H* out() {
        Reset();
        return &h_;
    }

private:
    void Reset() {
        if (h_) Close(h_);
        h_ = nullptr;
    }
    H h_ = nullptr;
};

using Alg = Owned<BCRYPT_ALG_HANDLE, CloseAlg>;
using Key = Owned<BCRYPT_KEY_HANDLE, CloseKey>;
using Hash = Owned<BCRYPT_HASH_HANDLE, CloseHash>;

// A run of bytes inside the file (or a buffer the verifier built).
struct Span {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

uint32_t Le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool Contains(Span s, const uint8_t* token, size_t n) {
    for (size_t i = 0; i + n <= s.size; ++i) {
        if (std::memcmp(s.data + i, token, n) == 0) return true;
    }
    return false;
}

// SHA-256 over the parts, in order.
bool Sha256(const std::vector<Span>& parts, uint8_t (&digest)[32]) {
    Alg alg;
    Hash hash;
    if (BCryptOpenAlgorithmProvider(alg.out(), BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptCreateHash(alg.get(), hash.out(), nullptr, 0, nullptr, 0, 0) != 0) return false;
    for (const Span& part : parts) {
        const uint8_t* p = part.data;
        size_t left = part.size;
        while (left > 0) {
            ULONG chunk = left > kChunk ? kChunk : static_cast<ULONG>(left);
            if (BCryptHashData(hash.get(), const_cast<PUCHAR>(p), chunk, 0) != 0) return false;
            p += chunk;
            left -= chunk;
        }
    }
    return BCryptFinishHash(hash.get(), digest, 32, 0) == 0;
}

std::string Hex(const uint8_t* p, size_t n) {
    static const char kDigits[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        out += kDigits[p[i] >> 4];
        out += kDigits[p[i] & 15];
    }
    return out;
}

// The ID of a 16-byte hash: each byte as two letters, the nibbles 0 to 15 mapped to a to p.
std::string IdFromHash(const uint8_t* p) {
    std::string id;
    for (size_t i = 0; i < 16; ++i) {
        id += static_cast<char>('a' + (p[i] >> 4));
        id += static_cast<char>('a' + (p[i] & 15));
    }
    return id;
}

std::string Base64(const uint8_t* data, size_t size) {
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < size; i += 3) {
        size_t left = size - i;
        uint32_t chunk = static_cast<uint32_t>(data[i]) << 16;
        if (left > 1) chunk |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (left > 2) chunk |= data[i + 2];
        out += kAlphabet[(chunk >> 18) & 63];
        out += kAlphabet[(chunk >> 12) & 63];
        out += left > 1 ? kAlphabet[(chunk >> 6) & 63] : '=';
        out += left > 2 ? kAlphabet[chunk & 63] : '=';
    }
    return out;
}

// The protobuf fields of a message: the number, the wire type and, for a length-delimited field,
// its bytes. Groups and the reserved wire types are refused, and so is any length past the end.
struct Field {
    uint32_t number = 0;
    uint32_t wire = 0;
    Span bytes;
};

bool ReadVarint(Span s, size_t& pos, uint64_t& value) {
    value = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (pos >= s.size) return false;
        uint8_t b = s.data[pos++];
        // The tenth byte holds bit 63 only, so a value above 1 does not fit in 64 bits.
        if (shift == 63 && (b & 0x7F) > 1) return false;
        value |= static_cast<uint64_t>(b & 0x7F) << shift;
        if (!(b & 0x80)) return true;
    }
    return false;
}

bool ReadFields(Span message, std::vector<Field>& fields) {
    size_t pos = 0;
    while (pos < message.size) {
        uint64_t tag = 0;
        if (!ReadVarint(message, pos, tag)) return false;
        uint64_t number = tag >> 3;
        if (number == 0 || number > 0x1FFFFFFF) return false;
        Field field;
        field.number = static_cast<uint32_t>(number);
        field.wire = static_cast<uint32_t>(tag & 7);
        size_t remaining = message.size - pos;
        switch (field.wire) {
            case 0: {
                uint64_t ignored = 0;
                if (!ReadVarint(message, pos, ignored)) return false;
                break;
            }
            case 1:
                if (remaining < 8) return false;
                pos += 8;
                break;
            case 5:
                if (remaining < 4) return false;
                pos += 4;
                break;
            case 2: {
                uint64_t length = 0;
                if (!ReadVarint(message, pos, length)) return false;
                if (length > message.size - pos) return false;
                field.bytes = Span{message.data + pos, static_cast<size_t>(length)};
                pos += static_cast<size_t>(length);
                break;
            }
            default:
                return false;
        }
        fields.push_back(field);
    }
    return true;
}

// The elements of a DER value, read in order. Lengths are minimal, as DER requires.
class Der {
public:
    explicit Der(Span s) : s_(s) {}
    bool Done() const { return pos_ == s_.size; }

    bool Next(uint8_t& tag, Span& content) {
        if (s_.size - pos_ < 2) return false;
        tag = s_.data[pos_++];
        uint8_t first = s_.data[pos_++];
        size_t length = first;
        if (first & 0x80) {
            size_t count = first & 0x7F;
            if (count == 0 || count > 4 || s_.size - pos_ < count) return false;
            length = 0;
            for (size_t i = 0; i < count; ++i) length = (length << 8) | s_.data[pos_++];
            if (length < 128 || (count > 1 && length < (size_t{1} << (8 * (count - 1))))) return false;
        }
        if (length > s_.size - pos_) return false;
        content = Span{s_.data + pos_, length};
        pos_ += length;
        return true;
    }

    bool Expect(uint8_t wanted, Span& content) {
        uint8_t tag = 0;
        return Next(tag, content) && tag == wanted;
    }

private:
    Span s_;
    size_t pos_ = 0;
};

// A positive INTEGER, minimal, as its magnitude without a leading zero.
bool PositiveInteger(Span content, Span& magnitude) {
    if (content.size == 0 || (content.data[0] & 0x80)) return false;
    if (content.size > 1 && content.data[0] == 0 && !(content.data[1] & 0x80)) return false;
    magnitude = content;
    if (content.size > 1 && content.data[0] == 0) {
        magnitude.data += 1;
        magnitude.size -= 1;
    }
    return !(magnitude.size == 1 && magnitude.data[0] == 0);
}

enum class KeyKind { Rsa, EcP256 };

struct ImportedKey {
    KeyKind kind = KeyKind::Rsa;
    size_t modulus_bytes = 0;  // RSA only: a signature is exactly this long
    Alg alg;
    Key key;
};

bool SameBytes(Span s, const uint8_t* b, size_t n) {
    return s.size == n && (n == 0 || std::memcmp(s.data, b, n) == 0);
}

bool ImportBlob(LPCWSTR algorithm, LPCWSTR blob_type, const std::vector<uint8_t>& blob, ImportedKey& out) {
    if (BCryptOpenAlgorithmProvider(out.alg.out(), algorithm, nullptr, 0) != 0) return false;
    return BCryptImportKeyPair(out.alg.get(), nullptr, blob_type, out.key.out(),
                               const_cast<PUCHAR>(blob.data()), static_cast<ULONG>(blob.size()), 0) == 0;
}

// RSA keys of 2048 to 4096 bits, with the top bit of the modulus set (so the size is exact).
bool ImportRsa(Span key, ImportedKey& out) {
    Der outer(key);
    Span seq;
    if (!outer.Expect(0x30, seq) || !outer.Done()) return false;
    Der numbers(seq);
    Span n, e, modulus, exponent;
    if (!numbers.Expect(0x02, n) || !numbers.Expect(0x02, e) || !numbers.Done()) return false;
    if (!PositiveInteger(n, modulus) || !PositiveInteger(e, exponent)) return false;
    if (modulus.size < 256 || modulus.size > 512 || !(modulus.data[0] & 0x80)) return false;
    if (exponent.size > 4) return false;

    std::vector<uint8_t> blob(sizeof(BCRYPT_RSAKEY_BLOB) + exponent.size + modulus.size);
    auto* header = reinterpret_cast<BCRYPT_RSAKEY_BLOB*>(blob.data());
    header->Magic = BCRYPT_RSAPUBLIC_MAGIC;
    header->BitLength = static_cast<ULONG>(modulus.size * 8);
    header->cbPublicExp = static_cast<ULONG>(exponent.size);
    header->cbModulus = static_cast<ULONG>(modulus.size);
    header->cbPrime1 = 0;
    header->cbPrime2 = 0;
    uint8_t* body = blob.data() + sizeof(BCRYPT_RSAKEY_BLOB);
    std::memcpy(body, exponent.data, exponent.size);
    std::memcpy(body + exponent.size, modulus.data, modulus.size);
    out.kind = KeyKind::Rsa;
    out.modulus_bytes = modulus.size;
    return ImportBlob(BCRYPT_RSA_ALGORITHM, BCRYPT_RSAPUBLIC_BLOB, blob, out);
}

// P-256 keys: an uncompressed point, 04 || X || Y.
bool ImportP256(Span point, ImportedKey& out) {
    if (point.size != 65 || point.data[0] != 0x04) return false;
    std::vector<uint8_t> blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
    auto* header = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob.data());
    header->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    header->cbKey = 32;
    std::memcpy(blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), point.data + 1, 64);
    out.kind = KeyKind::EcP256;
    return ImportBlob(BCRYPT_ECDSA_P256_ALGORITHM, BCRYPT_ECCPUBLIC_BLOB, blob, out);
}

// SubjectPublicKeyInfo: an RSA or P-256 key. Anything else is refused.
bool ImportKey(Span spki, ImportedKey& out) {
    Der top(spki);
    Span body, algorithm, bits;
    if (!top.Expect(0x30, body) || !top.Done()) return false;
    Der fields(body);
    if (!fields.Expect(0x30, algorithm) || !fields.Expect(0x03, bits) || !fields.Done()) return false;
    Der alg(algorithm);
    Span oid, params;
    uint8_t params_tag = 0;
    if (!alg.Expect(0x06, oid) || !alg.Next(params_tag, params) || !alg.Done()) return false;
    if (bits.size < 2 || bits.data[0] != 0) return false;
    Span key{bits.data + 1, bits.size - 1};
    if (SameBytes(oid, kOidRsa, sizeof kOidRsa)) {
        return params_tag == 0x05 && params.size == 0 && ImportRsa(key, out);
    }
    if (SameBytes(oid, kOidEcPublic, sizeof kOidEcPublic)) {
        return params_tag == 0x06 && SameBytes(params, kOidP256, sizeof kOidP256) && ImportP256(key, out);
    }
    return false;
}

// The DER signature of ECDSA (a SEQUENCE of r and s) as r || s, 32 bytes each.
bool EcdsaRaw(Span der, std::vector<uint8_t>& raw) {
    Der top(der);
    Span seq;
    if (!top.Expect(0x30, seq) || !top.Done()) return false;
    Der parts(seq);
    Span r, s, rm, sm;
    if (!parts.Expect(0x02, r) || !parts.Expect(0x02, s) || !parts.Done()) return false;
    if (!PositiveInteger(r, rm) || !PositiveInteger(s, sm)) return false;
    if (rm.size > 32 || sm.size > 32) return false;
    raw.assign(64, 0);
    std::memcpy(raw.data() + 32 - rm.size, rm.data, rm.size);
    std::memcpy(raw.data() + 64 - sm.size, sm.data, sm.size);
    return true;
}

// 1 when the signature of the digest verifies, 0 when it does not, -1 when it is malformed.
int VerifySignature(const ImportedKey& key, const uint8_t (&digest)[32], Span signature) {
    if (key.kind == KeyKind::Rsa) {
        if (signature.size != key.modulus_bytes) return -1;
        BCRYPT_PKCS1_PADDING_INFO info{BCRYPT_SHA256_ALGORITHM};
        NTSTATUS st = BCryptVerifySignature(key.key.get(), &info, const_cast<PUCHAR>(digest), 32,
                                            const_cast<PUCHAR>(signature.data),
                                            static_cast<ULONG>(signature.size), BCRYPT_PAD_PKCS1);
        return st == 0 ? 1 : 0;
    }
    std::vector<uint8_t> raw;
    if (!EcdsaRaw(signature, raw)) return -1;
    NTSTATUS st = BCryptVerifySignature(key.key.get(), nullptr, const_cast<PUCHAR>(digest), 32,
                                        raw.data(), static_cast<ULONG>(raw.size()), 0);
    return st == 0 ? 1 : 0;
}

// A proof's public_key (field 1) and signature (field 2), each exactly once.
bool ProofParts(Span proof, Span& key, Span& signature) {
    std::vector<Field> fields;
    if (!ReadFields(proof, fields)) return false;
    bool have_key = false, have_signature = false;
    for (const Field& f : fields) {
        if (f.number == 1) {
            if (f.wire != 2 || have_key) return false;
            key = f.bytes;
            have_key = true;
        } else if (f.number == 2) {
            if (f.wire != 2 || have_signature) return false;
            signature = f.bytes;
            have_signature = true;
        }
    }
    return have_key && have_signature;
}

}  // namespace

Verdict Verify(const uint8_t* bytes, size_t length, const char* expected_id) {
    Verdict v;
    if (!bytes || length < 12) return v;
    if (std::memcmp(bytes, "Cr24", 4) != 0 || Le32(bytes + 4) != 3) return v;
    uint32_t header_size = Le32(bytes + 8);
    if (header_size > kMaxHeader || header_size > length - 12) return v;

    Span header{bytes + 12, header_size};
    Span archive{bytes + 12 + header_size, length - 12 - header_size};
    // A header holding a zip end-of-directory token is refused, so it cannot pass for the archive's end.
    if (Contains(header, kEocd, sizeof kEocd) || Contains(header, kEocd64, sizeof kEocd64) ||
        Contains(header, kEocd64Record, sizeof kEocd64Record)) {
        return v;
    }
    if (archive.size < 4 || std::memcmp(archive.data, kLocalHeader, sizeof kLocalHeader) != 0) return v;

    std::vector<Field> fields;
    if (!ReadFields(header, fields)) return v;
    std::vector<Span> rsa_proofs, ecdsa_proofs;
    Span signed_header;
    bool have_signed = false;
    for (const Field& f : fields) {
        if (f.number == 2 || f.number == 3) {
            if (f.wire != 2 || rsa_proofs.size() + ecdsa_proofs.size() >= kMaxProofs) return v;
            (f.number == 2 ? rsa_proofs : ecdsa_proofs).push_back(f.bytes);
        } else if (f.number == 10000) {
            if (f.wire != 2 || have_signed) return v;
            signed_header = f.bytes;
            have_signed = true;
        }
    }
    if (!have_signed) return v;

    std::vector<Field> signed_fields;
    if (!ReadFields(signed_header, signed_fields)) return v;
    Span crx_id;
    bool have_id = false;
    for (const Field& f : signed_fields) {
        if (f.number != 1) continue;
        if (f.wire != 2 || have_id) return v;
        crx_id = f.bytes;
        have_id = true;
    }
    if (!have_id || crx_id.size != 16) return v;

    // Every proof signs the same message: the context, the signed header's length, the signed
    // header and the archive.
    uint8_t length_le[4] = {
        static_cast<uint8_t>(signed_header.size), static_cast<uint8_t>(signed_header.size >> 8),
        static_cast<uint8_t>(signed_header.size >> 16), static_cast<uint8_t>(signed_header.size >> 24)};
    std::vector<Span> message = {Span{reinterpret_cast<const uint8_t*>(kSignContext), sizeof kSignContext},
                                 Span{length_le, 4}, signed_header, archive};
    uint8_t digest[32];
    if (!Sha256(message, digest)) return v;

    bool have_developer = false;
    bool publisher = false;
    Span developer_spki;
    const std::string publisher_hash = AcceptedPublisherHash();
    for (int list = 0; list < 2; ++list) {
        const std::vector<Span>& proofs = list == 0 ? rsa_proofs : ecdsa_proofs;
        for (const Span& proof : proofs) {
            Span key_bytes, signature;
            if (!ProofParts(proof, key_bytes, signature)) return v;
            ImportedKey key;
            if (!ImportKey(key_bytes, key)) return v;
            if ((list == 0) != (key.kind == KeyKind::Rsa)) return v;
            int ok = VerifySignature(key, digest, signature);
            if (ok < 0) return v;
            if (ok == 0) {
                v.reason = Reason::Changed;
                return v;
            }
            uint8_t spki_hash[32];
            if (!Sha256({key_bytes}, spki_hash)) return v;
            if (std::memcmp(spki_hash, crx_id.data, 16) == 0) {
                have_developer = true;
                developer_spki = key_bytes;
            }
            if (list == 1 && Hex(spki_hash, 32) == publisher_hash) publisher = true;
        }
    }
    if (!have_developer) return v;
    if (!publisher) {
        v.reason = Reason::NotSigned;
        return v;
    }

    std::string id = IdFromHash(crx_id.data);
    if (expected_id && id != expected_id) {
        v.reason = Reason::OtherExtension;
        return v;
    }
    std::string key64 = Base64(developer_spki.data, developer_spki.size);
    if (key64.size() >= 1024) return v;

    v.reason = Reason::Ok;
    v.id = id;
    v.key_base64 = key64;
    v.archive_offset = 12 + static_cast<size_t>(header_size);
    return v;
}

}  // namespace crx

#ifdef WVSHIM_TEST

namespace crx {

// Test keys, made once per process when first asked for: developer keys 0 (RSA 2048), 1 (RSA
// 2048) and 2 (RSA 1024); publisher keys 1 and 2 (ECDSA P-256) and 3 (ECDSA P-384).
namespace test {
namespace {

using Bytes = std::vector<uint8_t>;

struct TestKey {
    Alg alg;
    Key key;
    Bytes spki;
    bool ecdsa = false;
};

std::unique_ptr<TestKey> g_developer[3];
std::unique_ptr<TestKey> g_publisher[4];

Bytes Cat(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

Bytes Tlv(uint8_t tag, const Bytes& content) {
    Bytes out{tag};
    size_t n = content.size();
    if (n < 128) {
        out.push_back(static_cast<uint8_t>(n));
    } else {
        Bytes len;
        for (size_t x = n; x > 0; x >>= 8) len.insert(len.begin(), static_cast<uint8_t>(x));
        out.push_back(static_cast<uint8_t>(0x80 | len.size()));
        out.insert(out.end(), len.begin(), len.end());
    }
    out.insert(out.end(), content.begin(), content.end());
    return out;
}

// A positive INTEGER from big-endian magnitude bytes.
Bytes DerInt(const uint8_t* p, size_t n) {
    while (n > 1 && *p == 0) {
        ++p;
        --n;
    }
    Bytes content;
    if (n == 0 || (p[0] & 0x80)) content.push_back(0);
    content.insert(content.end(), p, p + n);
    return Tlv(0x02, content);
}

Bytes Varint(uint64_t v) {
    Bytes out;
    while (v >= 0x80) {
        out.push_back(static_cast<uint8_t>(v | 0x80));
        v >>= 7;
    }
    out.push_back(static_cast<uint8_t>(v));
    return out;
}

Bytes LittleEndian32(uint32_t v) {
    return Bytes{static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
                 static_cast<uint8_t>(v >> 24)};
}

// A length-delimited protobuf field.
Bytes Delimited(uint32_t number, const Bytes& content) {
    Bytes out = Varint((static_cast<uint64_t>(number) << 3) | 2);
    Bytes len = Varint(content.size());
    out.insert(out.end(), len.begin(), len.end());
    out.insert(out.end(), content.begin(), content.end());
    return out;
}

bool ExportSpki(TestKey& k) {
    LPCWSTR type = k.ecdsa ? BCRYPT_ECCPUBLIC_BLOB : BCRYPT_RSAPUBLIC_BLOB;
    ULONG size = 0;
    if (BCryptExportKey(k.key.get(), nullptr, type, nullptr, 0, &size, 0) != 0) return false;
    Bytes blob(size);
    if (BCryptExportKey(k.key.get(), nullptr, type, blob.data(), size, &size, 0) != 0) return false;
    if (k.ecdsa) {
        auto* header = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob.data());
        size_t n = header->cbKey;
        if (n != 32 && n != 48) return false;
        const uint8_t* xy = blob.data() + sizeof(BCRYPT_ECCKEY_BLOB);
        Bytes point{0x04};
        point.insert(point.end(), xy, xy + 2 * n);
        Bytes curve = n == 32 ? Tlv(0x06, Bytes(kOidP256, kOidP256 + sizeof kOidP256))
                              : Tlv(0x06, Bytes(kOidP384, kOidP384 + sizeof kOidP384));
        Bytes alg = Tlv(0x30, Cat({Tlv(0x06, Bytes(kOidEcPublic, kOidEcPublic + sizeof kOidEcPublic)), curve}));
        k.spki = Tlv(0x30, Cat({alg, Tlv(0x03, Cat({Bytes{0}, point}))}));
        return true;
    }
    auto* header = reinterpret_cast<BCRYPT_RSAKEY_BLOB*>(blob.data());
    const uint8_t* e = blob.data() + sizeof(BCRYPT_RSAKEY_BLOB);
    const uint8_t* n = e + header->cbPublicExp;
    Bytes rsa = Tlv(0x30, Cat({DerInt(n, header->cbModulus), DerInt(e, header->cbPublicExp)}));
    Bytes alg = Tlv(0x30, Cat({Tlv(0x06, Bytes(kOidRsa, kOidRsa + sizeof kOidRsa)), Tlv(0x05, Bytes{})}));
    k.spki = Tlv(0x30, Cat({alg, Tlv(0x03, Cat({Bytes{0}, rsa}))}));
    return true;
}

std::unique_ptr<TestKey> MakeKey(LPCWSTR algorithm, ULONG bits, bool ecdsa) {
    auto k = std::make_unique<TestKey>();
    k->ecdsa = ecdsa;
    if (BCryptOpenAlgorithmProvider(k->alg.out(), algorithm, nullptr, 0) != 0) return nullptr;
    if (BCryptGenerateKeyPair(k->alg.get(), k->key.out(), bits, 0) != 0) return nullptr;
    if (BCryptFinalizeKeyPair(k->key.get(), 0) != 0) return nullptr;
    if (!ExportSpki(*k)) return nullptr;
    return k;
}

TestKey* Developer(int32_t which) {
    if (which < 0 || which > 2) return nullptr;
    if (!g_developer[which]) g_developer[which] = MakeKey(BCRYPT_RSA_ALGORITHM, which == 2 ? 1024 : 2048, false);
    return g_developer[which].get();
}

TestKey* Publisher(int32_t which) {
    if (which < 1 || which > 3) return nullptr;
    if (!g_publisher[which]) {
        g_publisher[which] = which == 3 ? MakeKey(BCRYPT_ECDSA_P384_ALGORITHM, 384, true)
                                        : MakeKey(BCRYPT_ECDSA_P256_ALGORITHM, 256, true);
    }
    return g_publisher[which].get();
}

bool Sign(TestKey& k, const uint8_t (&digest)[32], Bytes& sig) {
    if (!k.ecdsa) {
        BCRYPT_PKCS1_PADDING_INFO info{BCRYPT_SHA256_ALGORITHM};
        ULONG size = 0;
        if (BCryptSignHash(k.key.get(), &info, const_cast<PUCHAR>(digest), 32, nullptr, 0, &size,
                           BCRYPT_PAD_PKCS1) != 0) {
            return false;
        }
        sig.resize(size);
        if (BCryptSignHash(k.key.get(), &info, const_cast<PUCHAR>(digest), 32, sig.data(), size, &size,
                           BCRYPT_PAD_PKCS1) != 0) {
            return false;
        }
        sig.resize(size);
        return true;
    }
    ULONG size = 0;
    if (BCryptSignHash(k.key.get(), nullptr, const_cast<PUCHAR>(digest), 32, nullptr, 0, &size, 0) != 0) {
        return false;
    }
    Bytes raw(size);
    if (BCryptSignHash(k.key.get(), nullptr, const_cast<PUCHAR>(digest), 32, raw.data(), size, &size, 0) != 0) {
        return false;
    }
    raw.resize(size);
    size_t half = raw.size() / 2;
    sig = Tlv(0x30, Cat({DerInt(raw.data(), half), DerInt(raw.data() + half, half)}));
    return true;
}

// A CRX3 whose archive is the given bytes, signed by developer key dev and, when pub is set, by
// that publisher key.
bool BuildPackage(const uint8_t* archive, size_t archive_size, TestKey& dev, TestKey* pub, Bytes& out) {
    uint8_t hash[32];
    if (!Sha256({Span{dev.spki.data(), dev.spki.size()}}, hash)) return false;
    Bytes signed_header = Delimited(1, Bytes(hash, hash + 16));
    Bytes length_le = LittleEndian32(static_cast<uint32_t>(signed_header.size()));
    std::vector<Span> message = {Span{reinterpret_cast<const uint8_t*>(kSignContext), sizeof kSignContext},
                                 Span{length_le.data(), length_le.size()},
                                 Span{signed_header.data(), signed_header.size()}, Span{archive, archive_size}};
    uint8_t digest[32];
    if (!Sha256(message, digest)) return false;

    Bytes dev_sig;
    if (!Sign(dev, digest, dev_sig)) return false;
    Bytes header = Delimited(2, Cat({Delimited(1, dev.spki), Delimited(2, dev_sig)}));
    if (pub) {
        Bytes pub_sig;
        if (!Sign(*pub, digest, pub_sig)) return false;
        header = Cat({header, Delimited(3, Cat({Delimited(1, pub->spki), Delimited(2, pub_sig)}))});
    }
    header = Cat({header, Delimited(10000, signed_header)});
    out = Cat({Bytes{'C', 'r', '2', '4'}, LittleEndian32(3), LittleEndian32(static_cast<uint32_t>(header.size())), header});
    out.insert(out.end(), archive, archive + archive_size);
    return true;
}

}  // namespace

// The seams of wv_test_crx_* (wvshim.h). Each holds the test mutex for its call.
int32_t SetPublisher(int32_t which) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (which == 0) {
        g_publisher_hash = kWebStorePublisherHash;
        return S_OK;
    }
    TestKey* k = (which == 1 || which == 2) ? Publisher(which) : nullptr;
    if (!k) return E_INVALIDARG;
    uint8_t hash[32];
    if (!Sha256({Span{k->spki.data(), k->spki.size()}}, hash)) return E_FAIL;
    g_publisher_hash = Hex(hash, 32);
    return S_OK;
}

int32_t KeySpki(int32_t role, int32_t which, uint8_t* out, size_t capacity, size_t* length) {
    if (!length || (!out && capacity > 0)) return E_INVALIDARG;
    std::lock_guard<std::mutex> lock(g_mutex);
    TestKey* k = role == 0 ? Developer(which) : (role == 1 ? Publisher(which) : nullptr);
    if (!k) return E_INVALIDARG;
    *length = k->spki.size();
    if (capacity < k->spki.size()) return E_INVALIDARG;
    std::memcpy(out, k->spki.data(), k->spki.size());
    return S_OK;
}

int32_t Build(const uint8_t* archive, size_t archive_length, int32_t developer, int32_t publisher, uint8_t* out,
              size_t capacity, size_t* length) {
    if (!length || (!out && capacity > 0) || (!archive && archive_length > 0)) return E_INVALIDARG;
    std::lock_guard<std::mutex> lock(g_mutex);
    TestKey* dev = Developer(developer);
    if (!dev) return E_INVALIDARG;
    TestKey* pub = nullptr;
    if (publisher != 0) {
        pub = Publisher(publisher);
        if (!pub) return E_INVALIDARG;
    }
    Bytes package;
    if (!BuildPackage(archive, archive_length, *dev, pub, package)) return E_FAIL;
    *length = package.size();
    if (capacity < package.size()) return E_INVALIDARG;
    std::memcpy(out, package.data(), package.size());
    return S_OK;
}

}  // namespace test
}  // namespace crx

#endif

int32_t wv_crx_verify(const uint8_t* bytes, size_t length, const uint16_t* expected_id, int32_t* reason,
                      uint16_t* id, uint16_t* key_base64, size_t* archive_offset) {
    if (!reason || !id || !key_base64 || !archive_offset || (!bytes && length > 0)) return E_INVALIDARG;
    std::string expected;
    if (expected_id) {
        for (const uint16_t* p = expected_id; *p; ++p) {
            if (*p > 127) return E_INVALIDARG;
            expected += static_cast<char>(*p);
        }
    }
    crx::Verdict v = crx::Verify(bytes, length, expected_id ? expected.c_str() : nullptr);
    *reason = static_cast<int32_t>(v.reason);
    id[0] = 0;
    key_base64[0] = 0;
    *archive_offset = 0;
    if (v.reason != crx::Reason::Ok) return S_OK;
    for (size_t i = 0; i < v.id.size(); ++i) id[i] = static_cast<uint16_t>(v.id[i]);
    id[v.id.size()] = 0;
    for (size_t i = 0; i < v.key_base64.size(); ++i) key_base64[i] = static_cast<uint16_t>(v.key_base64[i]);
    key_base64[v.key_base64.size()] = 0;
    *archive_offset = v.archive_offset;
    return S_OK;
}

#ifdef WVSHIM_TEST

int32_t wv_test_crx_publisher(int32_t which) { return crx::test::SetPublisher(which); }

int32_t wv_test_crx_key_spki(int32_t role, int32_t which, uint8_t* out, size_t capacity, size_t* length) {
    return crx::test::KeySpki(role, which, out, capacity, length);
}

int32_t wv_test_crx_build(const uint8_t* archive, size_t archive_length, int32_t developer, int32_t publisher,
                          uint8_t* out, size_t capacity, size_t* length) {
    return crx::test::Build(archive, archive_length, developer, publisher, out, capacity, length);
}

#endif
