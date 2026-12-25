/* release_sign: the signing tool of goodnet's releases (tools\release.ps1). Ed25519 is Monocypher's
 * (third_party\monocypher); the random seed and the SHA-256 of a public key come from BCrypt.
 *
 *   release_sign keygen <dir>             writes <dir>\signing.key (64 bytes: the seed, then the public key),
 *                                         readable by the current user only, and prints public_key= and key_id=
 *   release_sign info <key>               prints public_key= and key_id= of a key file
 *   release_sign sign <key> <manifest>    writes <manifest>.sig: base64 of the signature over the manifest's bytes
 *   release_sign verify <hex> <manifest>  checks <manifest>.sig against the public key (64 hex digits)
 *
 * keygen never overwrites a key and refuses a folder inside a git checkout. Exit codes: 0 done, 1 error,
 * 2 the signature does not verify.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "monocypher-ed25519.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "crypt32.lib")

#define KEY_FILE_NAME L"signing.key"
#define SIG_SUFFIX L".sig"
#define MAX_INPUT (16u * 1024u * 1024u)
#define PATH_CHARS 32768

static int fail(const char* message) {
    fprintf(stderr, "release_sign: %s\n", message);
    return 1;
}

/* The absolute form of a path, in buffer (PATH_CHARS units). */
static int full_path(const wchar_t* path, wchar_t* buffer) {
    return GetFullPathNameW(path, PATH_CHARS, buffer, NULL) != 0;
}

/* Whether the folder or one of its parents holds a git entry: a secret never goes into a checkout. */
static int inside_checkout(const wchar_t* absolute) {
    static wchar_t dir[PATH_CHARS];
    static wchar_t probe[PATH_CHARS];
    wcscpy_s(dir, PATH_CHARS, absolute);
    for (;;) {
        swprintf_s(probe, PATH_CHARS, L"%ls\\.git", dir);
        if (GetFileAttributesW(probe) != INVALID_FILE_ATTRIBUTES) return 1;
        wchar_t* slash = wcsrchr(dir, L'\\');
        if (!slash) return 0;
        *slash = L'\0';
    }
}

static int read_file(const wchar_t* path, uint8_t** data, DWORD* length) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart > MAX_INPUT) {
        CloseHandle(h);
        return 0;
    }
    uint8_t* buffer = malloc(size.QuadPart > 0 ? (size_t)size.QuadPart : 1);
    if (!buffer) {
        CloseHandle(h);
        return 0;
    }
    DWORD done = 0;
    DWORD total = (DWORD)size.QuadPart;
    while (done < total) {
        DWORD got = 0;
        if (!ReadFile(h, buffer + done, total - done, &got, NULL) || got == 0) {
            free(buffer);
            CloseHandle(h);
            return 0;
        }
        done += got;
    }
    CloseHandle(h);
    *data = buffer;
    *length = total;
    return 1;
}

/* Writes a file. create_new: fail when it exists; otherwise it is replaced. private_only: only the current
 * user may read or write it (a protected DACL with one entry for the user's SID). */
static int write_file(const wchar_t* path, const uint8_t* data, DWORD length, int create_new, int private_only) {
    SECURITY_ATTRIBUTES sa;
    SECURITY_ATTRIBUTES* sap = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    LPWSTR sid_text = NULL;
    TOKEN_USER* user = NULL;
    HANDLE token = NULL;
    int ok = 0;
    if (private_only) {
        DWORD need = 0;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) goto done;
        GetTokenInformation(token, TokenUser, NULL, 0, &need);
        user = malloc(need);
        if (!user || !GetTokenInformation(token, TokenUser, user, need, &need)) goto done;
        if (!ConvertSidToStringSidW(user->User.Sid, &sid_text)) goto done;
        wchar_t sddl[256];
        swprintf_s(sddl, 256, L"D:P(A;;FA;;;%ls)", sid_text);
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, NULL)) goto done;
        sa.nLength = sizeof sa;
        sa.lpSecurityDescriptor = sd;
        sa.bInheritHandle = FALSE;
        sap = &sa;
    }
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, sap, create_new ? CREATE_NEW : CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) goto done;
    DWORD written = 0;
    ok = WriteFile(h, data, length, &written, NULL) && written == length;
    CloseHandle(h);
done:
    if (sd) LocalFree(sd);
    if (sid_text) LocalFree(sid_text);
    free(user);
    if (token) CloseHandle(token);
    return ok;
}

static void to_hex(const uint8_t* bytes, size_t n, char* out) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 15];
    }
    out[2 * n] = '\0';
}

static int from_hex(const char* text, uint8_t* out, size_t n) {
    if (strlen(text) != 2 * n) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned value = 0;
        for (int j = 0; j < 2; j++) {
            char c = text[2 * i + j];
            unsigned d;
            if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
            else return 0;
            value = value * 16 + d;
        }
        out[i] = (uint8_t)value;
    }
    return 1;
}

static int sha256(const uint8_t* data, DWORD length, uint8_t out[32]) {
    BCRYPT_ALG_HANDLE alg = NULL;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0) return 0;
    int ok = BCryptHash(alg, NULL, 0, (PUCHAR)data, length, out, 32) == 0;
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

/* The key id: 31 bits from the SHA-256 of the public key, never 0. */
static uint32_t key_id_of(const uint8_t public_key[32]) {
    uint8_t digest[32];
    if (!sha256(public_key, 32, digest)) return 0;
    uint32_t id = ((uint32_t)digest[0] << 24 | (uint32_t)digest[1] << 16 | (uint32_t)digest[2] << 8 | digest[3]) & 0x7fffffffu;
    return id == 0 ? 1 : id;
}

static void print_identity(const uint8_t public_key[32]) {
    char hex[65];
    to_hex(public_key, 32, hex);
    printf("public_key=%s\n", hex);
    printf("key_id=%lu\n", (unsigned long)key_id_of(public_key));
}

static int keygen(const wchar_t* dir_arg) {
    wchar_t dir[PATH_CHARS];
    wchar_t key_path[PATH_CHARS];
    if (!full_path(dir_arg, dir)) return fail("cannot read the folder path");
    if (inside_checkout(dir)) return fail("refusing a folder inside a git checkout: keep the key outside the repository");
    DWORD attrs = GetFileAttributesW(dir);
    if (attrs == INVALID_FILE_ATTRIBUTES && !CreateDirectoryW(dir, NULL)) return fail("cannot create the folder");
    swprintf_s(key_path, PATH_CHARS, L"%ls\\%ls", dir, KEY_FILE_NAME);

    uint8_t seed[32];
    uint8_t secret[64];
    uint8_t public_key[32];
    if (BCryptGenRandom(NULL, seed, sizeof seed, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return fail("no random seed");
    crypto_ed25519_key_pair(secret, public_key, seed);
    SecureZeroMemory(seed, sizeof seed);

    /* A key file already there is never replaced: the signing key of a release must not change silently. */
    if (!write_file(key_path, secret, 64, 1, 1)) {
        SecureZeroMemory(secret, sizeof secret);
        if (GetLastError() == ERROR_FILE_EXISTS) return fail("signing.key already exists; keygen will not replace it");
        return fail("cannot write the key file");
    }
    SecureZeroMemory(secret, sizeof secret);
    print_identity(public_key);
    return 0;
}

static int load_key(const wchar_t* path, uint8_t secret[64]) {
    uint8_t* data = NULL;
    DWORD length = 0;
    if (!read_file(path, &data, &length)) return 0;
    int ok = length == 64;
    if (ok) memcpy(secret, data, 64);
    SecureZeroMemory(data, length);
    free(data);
    return ok;
}

static int info(const wchar_t* key_path) {
    uint8_t secret[64];
    if (!load_key(key_path, secret)) return fail("cannot read a 64-byte key file");
    print_identity(secret + 32);
    SecureZeroMemory(secret, sizeof secret);
    return 0;
}

static int sign(const wchar_t* key_path, const wchar_t* manifest_path) {
    uint8_t secret[64];
    uint8_t* message = NULL;
    DWORD length = 0;
    uint8_t signature[64];
    if (!load_key(key_path, secret)) return fail("cannot read a 64-byte key file");
    if (!read_file(manifest_path, &message, &length)) {
        SecureZeroMemory(secret, sizeof secret);
        return fail("cannot read the manifest");
    }
    crypto_ed25519_sign(signature, secret, message, length);
    SecureZeroMemory(secret, sizeof secret);
    free(message);

    DWORD b64_chars = 0;
    if (!CryptBinaryToStringA(signature, 64, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &b64_chars)) {
        return fail("cannot encode the signature");
    }
    char* text = malloc(b64_chars + 2);
    if (!text || !CryptBinaryToStringA(signature, 64, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, text, &b64_chars)) {
        free(text);
        return fail("cannot encode the signature");
    }
    text[b64_chars] = '\n';
    text[b64_chars + 1] = '\0';

    wchar_t sig_path[PATH_CHARS];
    swprintf_s(sig_path, PATH_CHARS, L"%ls%ls", manifest_path, SIG_SUFFIX);
    int ok = write_file(sig_path, (const uint8_t*)text, (DWORD)(b64_chars + 1), 0, 0);
    free(text);
    return ok ? 0 : fail("cannot write the signature file");
}

static int verify(const char* hex, const wchar_t* manifest_path) {
    uint8_t public_key[32];
    if (!from_hex(hex, public_key, 32)) return fail("the public key is 64 hex digits");
    uint8_t* message = NULL;
    DWORD length = 0;
    if (!read_file(manifest_path, &message, &length)) return fail("cannot read the manifest");

    wchar_t sig_path[PATH_CHARS];
    swprintf_s(sig_path, PATH_CHARS, L"%ls%ls", manifest_path, SIG_SUFFIX);
    uint8_t* sig_text = NULL;
    DWORD sig_length = 0;
    if (!read_file(sig_path, &sig_text, &sig_length)) {
        free(message);
        return fail("cannot read the signature file");
    }
    uint8_t signature[64];
    DWORD bytes = 64;
    int decoded = CryptStringToBinaryA((LPCSTR)sig_text, sig_length, CRYPT_STRING_BASE64, signature, &bytes, NULL, NULL);
    free(sig_text);
    if (!decoded || bytes != 64) {
        free(message);
        return fail("the signature file is not base64 of 64 bytes");
    }
    int good = crypto_ed25519_check(signature, public_key, message, length) == 0;
    free(message);
    if (!good) {
        printf("signature does not verify\n");
        return 2;
    }
    printf("ok\n");
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && wcscmp(argv[1], L"keygen") == 0) return keygen(argv[2]);
    if (argc == 3 && wcscmp(argv[1], L"info") == 0) return info(argv[2]);
    if (argc == 4 && wcscmp(argv[1], L"sign") == 0) return sign(argv[2], argv[3]);
    if (argc == 4 && wcscmp(argv[1], L"verify") == 0) {
        char hex[65];
        size_t n = wcslen(argv[2]);
        if (n != 64) return fail("the public key is 64 hex digits");
        for (size_t i = 0; i < n; i++) hex[i] = (char)argv[2][i];
        hex[n] = '\0';
        return verify(hex, argv[3]);
    }
    fprintf(stderr, "usage: release_sign keygen <dir> | info <key> | sign <key> <manifest> | verify <hex> <manifest>\n");
    return 1;
}
