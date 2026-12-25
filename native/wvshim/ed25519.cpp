// Ed25519 verification for the updater's signed manifest (RFC 8032), over Monocypher's optional
// Ed25519 (third_party/monocypher). The check reads the bytes it is given and touches no object, so it
// may run on any thread.
#define WVSHIM_BUILD
#include "wvshim.h"

#include "monocypher-ed25519.h"

int32_t wv_ed25519_verify(const uint8_t* public_key, const uint8_t* signature, const uint8_t* message,
                          size_t length) {
    static const uint8_t empty[1] = {0};
    if (!public_key || !signature || (!message && length > 0)) return 0;
    const uint8_t* text = message ? message : empty;
    return crypto_ed25519_check(signature, public_key, text, length) == 0 ? 1 : 0;
}

#ifdef WVSHIM_TEST
int32_t wv_test_ed25519_sign(const uint8_t* seed, const uint8_t* message, size_t length, uint8_t* signature) {
    static const uint8_t empty[1] = {0};
    if (!seed || !signature || (!message && length > 0)) return 0;
    uint8_t secret[64];
    uint8_t public_key[32];
    crypto_ed25519_key_pair(secret, public_key, const_cast<uint8_t*>(seed));
    crypto_ed25519_sign(signature, secret, message ? message : empty, length);
    return 1;
}
#endif
