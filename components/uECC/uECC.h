/* micro-ecc – small ECC implementation
 * Copyright (c) 2014, Kenneth MacKay.  BSD 2-clause licence.
 *
 * This header exposes only the secp224r1 (P-224) curve as required by the
 * OpenHaystack / Apple Find My protocol.
 *
 * Key sizes for P-224
 *   Private key : 28 bytes
 *   Public key  : 56 bytes (uncompressed x||y, without 0x04 prefix)
 */

#ifndef _MICRO_ECC_H_
#define _MICRO_ECC_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Curve handle ─────────────────────────────────────────────────────────── */

struct uECC_Curve_t;
typedef const struct uECC_Curve_t *uECC_Curve;

#if uECC_SUPPORTS_secp224r1
/** Return the secp224r1 (P-224) curve descriptor. */
uECC_Curve uECC_secp224r1(void);
#endif

/* ── RNG callback ────────────────────────────────────────────────────────── */

/**
 * @brief Random number generator callback type.
 *
 * The function must fill @p dest with @p size cryptographically secure random
 * bytes and return 1 on success, 0 on failure.
 */
typedef int (*uECC_RNG_Function)(uint8_t *dest, unsigned size);

/**
 * @brief Register the RNG function used for key generation.
 *
 * On ESP32 connect this to esp_fill_random():
 * @code
 *   static int rng_wrapper(uint8_t *dest, unsigned size) {
 *       esp_fill_random(dest, size);
 *       return 1;
 *   }
 *   uECC_set_rng(rng_wrapper);
 * @endcode
 */
void uECC_set_rng(uECC_RNG_Function rng_function);

/** Return the currently registered RNG function. */
uECC_RNG_Function uECC_get_rng(void);

/* ── Key sizes ───────────────────────────────────────────────────────────── */

/** Return the private-key size in bytes for @p curve. */
int uECC_curve_private_key_size(uECC_Curve curve);

/** Return the public-key size in bytes for @p curve (= 2 × private-key size). */
int uECC_curve_public_key_size(uECC_Curve curve);

/* ── Key generation ──────────────────────────────────────────────────────── */

/**
 * @brief Generate a new ECC key pair.
 *
 * @param[out] public_key   Buffer of uECC_curve_public_key_size() bytes.
 * @param[out] private_key  Buffer of uECC_curve_private_key_size() bytes.
 * @param[in]  curve        Curve descriptor.
 * @return 1 on success, 0 on failure.
 */
int uECC_make_key(uint8_t *public_key,
                  uint8_t *private_key,
                  uECC_Curve curve);

/**
 * @brief Compute the public key corresponding to @p private_key.
 *
 * @param[in]  private_key  Private key (uECC_curve_private_key_size() bytes).
 * @param[out] public_key   Buffer of uECC_curve_public_key_size() bytes.
 * @param[in]  curve        Curve descriptor.
 * @return 1 on success, 0 if the private key is invalid.
 */
int uECC_compute_public_key(const uint8_t *private_key,
                            uint8_t       *public_key,
                            uECC_Curve     curve);

/**
 * @brief Validate a public key.
 *
 * @return 1 if @p public_key is a valid point on @p curve, 0 otherwise.
 */
int uECC_valid_public_key(const uint8_t *public_key, uECC_Curve curve);

/* ── ECDH ────────────────────────────────────────────────────────────────── */

/**
 * @brief Compute a shared secret via ECDH.
 *
 * @param[out] secret      Buffer of uECC_curve_private_key_size() bytes.
 * @param[in]  public_key  Peer's public key.
 * @param[in]  private_key Our private key.
 * @param[in]  curve       Curve descriptor.
 * @return 1 on success, 0 on failure.
 */
int uECC_shared_secret(const uint8_t *public_key,
                       const uint8_t *private_key,
                       uint8_t       *secret,
                       uECC_Curve     curve);

#ifdef __cplusplus
}
#endif

#endif /* _MICRO_ECC_H_ */
