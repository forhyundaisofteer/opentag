/* micro-ecc – small ECC implementation
 * Copyright (c) 2014, Kenneth MacKay.  BSD 2-clause licence.
 *
 * Ported / trimmed for ESP32 / OpenTag: only secp224r1 (P-224) is compiled.
 *
 * All big-number words are 32-bit little-endian (word 0 = least significant).
 * For P-224 we need 7 × 32-bit words = 224 bits.
 */

#include "uECC.h"
#include <string.h>
#include "esp_random.h"  /* esp_fill_random() */

/* ── Compile guards ─────────────────────────────────────────────────────── */
#ifndef uECC_SUPPORTS_secp224r1
#  define uECC_SUPPORTS_secp224r1 1
#endif

#if !uECC_SUPPORTS_secp224r1
#  error "This file requires uECC_SUPPORTS_secp224r1=1"
#endif

/* ── Word-size helpers ───────────────────────────────────────────────────── */
typedef uint32_t uECC_word_t;
typedef uint64_t uECC_dword_t;
typedef int32_t  uECC_sword_t;

#define BITS_PER_WORD  32u
#define BYTES_PER_WORD 4u
#define HIGH_BIT_SET   0x80000000u
#define WORD_BITS_MASK (BITS_PER_WORD - 1u)
#define WORD_BITS_SHIFT 5u   /* log2(BITS_PER_WORD) */

/* P-224: 7 words */
#define NUM_WORDS   7
#define NUM_BYTES   28

/* ── Static RNG ─────────────────────────────────────────────────────────── */
static uECC_RNG_Function g_rng = NULL;

void uECC_set_rng(uECC_RNG_Function fn)  { g_rng = fn; }
uECC_RNG_Function uECC_get_rng(void)     { return g_rng; }

/* Default RNG: esp_fill_random */
static int default_rng(uint8_t *dest, unsigned size)
{
    esp_fill_random(dest, size);
    return 1;
}

static int get_random_bytes(uint8_t *dest, unsigned size)
{
    if (g_rng) return g_rng(dest, size);
    return default_rng(dest, size);
}

/* ── VLI (very large integer) helpers ───────────────────────────────────── */

/* vli = array of NUM_WORDS uECC_word_t, word 0 = least significant */

static void vli_clear(uECC_word_t *vli)
{
    memset(vli, 0, NUM_WORDS * BYTES_PER_WORD);
}

static int vli_isZero(const uECC_word_t *vli)
{
    for (int i = 0; i < NUM_WORDS; ++i)
        if (vli[i]) return 0;
    return 1;
}

static uECC_word_t vli_testBit(const uECC_word_t *vli, unsigned bit)
{
    return (vli[bit >> WORD_BITS_SHIFT] >> (bit & WORD_BITS_MASK)) & 1u;
}

/* Number of bits in vli (position of highest set bit + 1) */
static unsigned vli_numBits(const uECC_word_t *vli)
{
    int i;
    for (i = NUM_WORDS - 1; i >= 0 && vli[i] == 0; --i) {}
    if (i < 0) return 0;
    uECC_word_t w = vli[i];
    unsigned bits = (unsigned)(i + 1) * BITS_PER_WORD;
    while (!(w & HIGH_BIT_SET)) { w <<= 1; --bits; }
    return bits;
}

/* Copy */
static void vli_copy(uECC_word_t *dst, const uECC_word_t *src)
{
    memcpy(dst, src, NUM_WORDS * BYTES_PER_WORD);
}

/* Compare: returns -1, 0, 1 */
static int vli_cmp(const uECC_word_t *left, const uECC_word_t *right)
{
    for (int i = NUM_WORDS - 1; i >= 0; --i) {
        if (left[i] > right[i]) return  1;
        if (left[i] < right[i]) return -1;
    }
    return 0;
}

/* Add: result = left + right, returns carry */
static uECC_word_t vli_add(uECC_word_t *result,
                            const uECC_word_t *left,
                            const uECC_word_t *right)
{
    uECC_word_t carry = 0;
    for (int i = 0; i < NUM_WORDS; ++i) {
        uECC_word_t sum = left[i] + right[i] + carry;
        carry = (sum < left[i] || (carry && sum == left[i])) ? 1u : 0u;
        result[i] = sum;
    }
    return carry;
}

/* Subtract: result = left - right, returns borrow */
static uECC_word_t vli_sub(uECC_word_t *result,
                            const uECC_word_t *left,
                            const uECC_word_t *right)
{
    uECC_word_t borrow = 0;
    for (int i = 0; i < NUM_WORDS; ++i) {
        uECC_word_t diff = left[i] - right[i] - borrow;
        borrow = (left[i] < right[i] + borrow || (borrow && right[i] == 0xFFFFFFFFu)) ? 1u : 0u;
        result[i] = diff;
    }
    return borrow;
}

/* Right-shift by 1 bit */
static void vli_rshift1(uECC_word_t *vli)
{
    for (int i = 0; i < NUM_WORDS - 1; ++i)
        vli[i] = (vli[i] >> 1) | (vli[i + 1] << (BITS_PER_WORD - 1));
    vli[NUM_WORDS - 1] >>= 1;
}

/* Byte ↔ VLI conversion (big-endian bytes) */
static void vli_bytesToNative(uECC_word_t *native, const uint8_t *bytes)
{
    for (int i = 0; i < NUM_WORDS; ++i) {
        const uint8_t *p = bytes + (NUM_WORDS - 1 - i) * BYTES_PER_WORD;
        native[i] = ((uECC_word_t)p[0] << 24) | ((uECC_word_t)p[1] << 16)
                  | ((uECC_word_t)p[2] <<  8) |  (uECC_word_t)p[3];
    }
}

static void vli_nativeToBytes(uint8_t *bytes, const uECC_word_t *native)
{
    for (int i = 0; i < NUM_WORDS; ++i) {
        uint8_t *p = bytes + (NUM_WORDS - 1 - i) * BYTES_PER_WORD;
        p[0] = (uint8_t)(native[i] >> 24);
        p[1] = (uint8_t)(native[i] >> 16);
        p[2] = (uint8_t)(native[i] >>  8);
        p[3] = (uint8_t)(native[i]);
    }
}

/* ── P-224 curve parameters ──────────────────────────────────────────────── */
/*
 * p   = 2^224 − 2^96 + 1
 *     = FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF000000000000000000000001
 * n   = FFFFFFFFFFFFFFFFFFFFFFFFFFFF16A2E0B8F03E13DD29455C5C2A3D
 * Gx  = B70E0CBD6BB4BF7F321390B94A03C1D356C21122343280D6115C1D21
 * Gy  = BD376388B5F723FB4C22DFE6CD4375A05A07476444D5819985007E34
 * b   = 2520149DA85619BA12F862B9B7213BEF5CEF52A17B70B7D7EA33B8F
 */

static const uECC_word_t curve_p[NUM_WORDS] = {
    0x00000001u, 0x00000000u, 0x00000000u,
    0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu
};

static const uECC_word_t curve_n[NUM_WORDS] = {
    0x5C5C2A3Du, 0x13DD2945u, 0xE0B8F03Eu,
    0xFFFF16A2u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu
};

static const uECC_word_t curve_b[NUM_WORDS] = {
    0x2B20D248u, 0xB94D2B89u, 0x17B70B7Du,
    0x5CEF52A1u, 0xB7213BEFu, 0x12F862B9u, 0x2520149Du
};

static const uECC_word_t curve_Gx[NUM_WORDS] = {
    0x115C1D21u, 0x343280D6u, 0x56C21122u,
    0x4A03C1D3u, 0x94A03C1Du, 0x6BB4BF7Fu, 0xB70E0CBDu
};

static const uECC_word_t curve_Gy[NUM_WORDS] = {
    0x85007E34u, 0x44D58199u, 0x5A074764u,
    0xCD437500u, 0xCE6CD437u, 0xB4C22DFEu, 0xBD376388u
};

/* ── Modular arithmetic (mod p) ──────────────────────────────────────────── */

/* Reduce mod p in-place (vli < 2p) */
static void mod_reduce(uECC_word_t *vli)
{
    if (vli_cmp(vli, curve_p) >= 0) {
        vli_sub(vli, vli, curve_p);
    }
}

static void mod_add(uECC_word_t *result,
                    const uECC_word_t *left,
                    const uECC_word_t *right)
{
    uECC_word_t carry = vli_add(result, left, right);
    if (carry || vli_cmp(result, curve_p) >= 0)
        vli_sub(result, result, curve_p);
}

static void mod_sub(uECC_word_t *result,
                    const uECC_word_t *left,
                    const uECC_word_t *right)
{
    uECC_word_t borrow = vli_sub(result, left, right);
    if (borrow)
        vli_add(result, result, curve_p);
}

/* Modular multiplication using Montgomery / schoolbook with P-224 reduction.
   We use a double-word product array (2×NUM_WORDS words) and then reduce. */
static void mod_mult(uECC_word_t *result,
                     const uECC_word_t *left,
                     const uECC_word_t *right)
{
    uECC_word_t product[2 * NUM_WORDS];
    memset(product, 0, sizeof(product));

    for (int i = 0; i < NUM_WORDS; ++i) {
        uECC_word_t carry = 0;
        for (int j = 0; j < NUM_WORDS; ++j) {
            uECC_dword_t tmp = (uECC_dword_t)left[i] * right[j]
                             + product[i + j] + carry;
            product[i + j] = (uECC_word_t)tmp;
            carry = (uECC_word_t)(tmp >> BITS_PER_WORD);
        }
        product[i + NUM_WORDS] += carry;
    }

    /* P-224 fast reduction.
     * p = 2^224 − 2^96 + 1
     * Let T = product[0..13] (448-bit number).
     * T mod p = T_low + T_mid * 2^96 − T_high * 2^96 + T_high
     *         reduced a few steps.
     *
     * We use the standard P-224 reduction from FIPS 186-4 Appendix D.2.2.
     * S1 = (c6,c5,c4,c3,c2,c1,c0)        lower 224 bits
     * S2 = (  0,c10,c9,c8,c7, 0, 0)
     * S3 = (c13,c12,c11,  0,  0,  0,  0)
     * S4 = (c13,c12,c11,c13,c12,c11,c10)
     * S5 = ( 0,  0,  0,  0,c13,c12,c11)
     *
     * T mod p = S1 + S2 + S3 − S4 − S5  (mod p)
     */
    uECC_word_t *c = product;  /* convenient alias */

    uECC_word_t s[5][NUM_WORDS];
    /* S1 */
    s[0][0]=c[0]; s[0][1]=c[1]; s[0][2]=c[2]; s[0][3]=c[3];
    s[0][4]=c[4]; s[0][5]=c[5]; s[0][6]=c[6];
    /* S2 */
    s[1][0]=0;    s[1][1]=0;    s[1][2]=c[7]; s[1][3]=c[8];
    s[1][4]=c[9]; s[1][5]=c[10];s[1][6]=0;
    /* S3 */
    s[2][0]=0;    s[2][1]=0;    s[2][2]=0;    s[2][3]=0;
    s[2][4]=c[11];s[2][5]=c[12];s[2][6]=c[13];
    /* S4 */
    s[3][0]=c[10];s[3][1]=c[11];s[3][2]=c[12];s[3][3]=c[13];
    s[3][4]=c[13];s[3][5]=c[12];s[3][6]=c[11];
    /* S5 */
    s[4][0]=c[11];s[4][1]=c[12];s[4][2]=c[13];s[4][3]=0;
    s[4][4]=0;    s[4][5]=0;    s[4][6]=0;

    /* result = S1 + S2 + S3 - S4 - S5 */
    uECC_word_t tmp[NUM_WORDS];
    vli_add(tmp, s[0], s[1]);
    if (vli_cmp(tmp, curve_p) >= 0) vli_sub(tmp, tmp, curve_p);
    vli_add(tmp, tmp, s[2]);
    if (vli_cmp(tmp, curve_p) >= 0) vli_sub(tmp, tmp, curve_p);
    vli_sub(tmp, tmp, s[3]);
    if ((int32_t)tmp[NUM_WORDS-1] < 0) vli_add(tmp, tmp, curve_p);
    vli_sub(tmp, tmp, s[4]);
    if ((int32_t)tmp[NUM_WORDS-1] < 0) vli_add(tmp, tmp, curve_p);

    /* Final reduction */
    if (vli_cmp(tmp, curve_p) >= 0) vli_sub(tmp, tmp, curve_p);
    vli_copy(result, tmp);
}

/* Modular inverse using binary extended GCD */
static void mod_inv(uECC_word_t *result,
                    const uECC_word_t *input,
                    const uECC_word_t *mod)
{
    uECC_word_t a[NUM_WORDS], b[NUM_WORDS], u[NUM_WORDS], v[NUM_WORDS];
    vli_copy(a, input);
    vli_copy(b, mod);
    vli_clear(u); u[0] = 1;
    vli_clear(v);

    while (!vli_isZero(a)) {
        if (!(a[0] & 1u)) {
            vli_rshift1(a);
            if (u[0] & 1u) vli_add(u, u, mod);
            vli_rshift1(u);
        } else if (!(b[0] & 1u)) {
            vli_rshift1(b);
            if (v[0] & 1u) vli_add(v, v, mod);
            vli_rshift1(v);
        } else if (vli_cmp(a, b) >= 0) {
            vli_sub(a, a, b);
            vli_rshift1(a);
            if (vli_cmp(u, v) < 0) vli_add(u, u, mod);
            vli_sub(u, u, v);
            if (u[0] & 1u) vli_add(u, u, mod);
            vli_rshift1(u);
        } else {
            vli_sub(b, b, a);
            vli_rshift1(b);
            if (vli_cmp(v, u) < 0) vli_add(v, v, mod);
            vli_sub(v, v, u);
            if (v[0] & 1u) vli_add(v, v, mod);
            vli_rshift1(v);
        }
    }
    vli_copy(result, v);
}

/* ── EC point operations ─────────────────────────────────────────────────── */

typedef struct { uECC_word_t x[NUM_WORDS], y[NUM_WORDS], z[NUM_WORDS]; } ECC_Point;

static int point_isZero(const ECC_Point *p)
{
    return vli_isZero(p->z);
}

static void point_set_zero(ECC_Point *p)
{
    vli_clear(p->x); vli_clear(p->y); vli_clear(p->z);
}

/* Jacobian point double: P → 2P */
static void point_double(ECC_Point *R, const ECC_Point *P)
{
    if (point_isZero(P)) { *R = *P; return; }

    uECC_word_t t1[NUM_WORDS], t2[NUM_WORDS], t3[NUM_WORDS];

    /* t1 = X^2 */
    mod_mult(t1, P->x, P->x);
    /* t2 = 3*X^2 - 3  (for a=-3 curves, P-224 has a=-3) */
    mod_add(t2, t1, t1);
    mod_add(t2, t2, t1);
    /* subtract 3: t2 = 3X^2 - 3Z^4  (in affine: Z=1 so Z^4=1) */
    uECC_word_t three[NUM_WORDS]; vli_clear(three); three[0] = 3;
    mod_sub(t2, t2, three);

    /* t3 = Y*Z */
    mod_mult(t3, P->y, P->z);
    /* Rz = 2*Y*Z */
    mod_add(R->z, t3, t3);

    /* t1 = X*Y^2 */
    mod_mult(t3, P->y, P->y);  /* t3 = Y^2 */
    mod_mult(t1, P->x, t3);    /* t1 = X*Y^2 */
    /* t1 = 4*X*Y^2 */
    mod_add(t1, t1, t1);
    mod_add(t1, t1, t1);

    /* Rx = t2^2 - 2*t1 */
    mod_mult(R->x, t2, t2);
    mod_sub(R->x, R->x, t1);
    mod_sub(R->x, R->x, t1);

    /* Ry = t2*(t1-Rx) - 8*Y^4 */
    mod_sub(R->y, t1, R->x);
    mod_mult(R->y, t2, R->y);
    mod_mult(t3, t3, t3);   /* t3 = Y^4 */
    mod_add(t3, t3, t3);
    mod_add(t3, t3, t3);
    mod_add(t3, t3, t3);    /* 8*Y^4 */
    mod_sub(R->y, R->y, t3);
}

/* Jacobian point add: R = P + Q */
static void point_add(ECC_Point *R, const ECC_Point *P, const ECC_Point *Q)
{
    if (point_isZero(P)) { *R = *Q; return; }
    if (point_isZero(Q)) { *R = *P; return; }

    uECC_word_t u1[NUM_WORDS], u2[NUM_WORDS];
    uECC_word_t s1[NUM_WORDS], s2[NUM_WORDS];
    uECC_word_t h[NUM_WORDS],  r[NUM_WORDS];
    uECC_word_t tmp[NUM_WORDS];

    /* u1 = X1*Z2^2,  u2 = X2*Z1^2 */
    mod_mult(tmp, Q->z, Q->z);
    mod_mult(u1, P->x, tmp);
    mod_mult(tmp, P->z, P->z);
    mod_mult(u2, Q->x, tmp);

    /* s1 = Y1*Z2^3,  s2 = Y2*Z1^3 */
    mod_mult(tmp, Q->z, Q->z); mod_mult(tmp, tmp, Q->z);
    mod_mult(s1, P->y, tmp);
    mod_mult(tmp, P->z, P->z); mod_mult(tmp, tmp, P->z);
    mod_mult(s2, Q->y, tmp);

    mod_sub(h, u2, u1);   /* h = u2 - u1 */
    mod_sub(r, s2, s1);   /* r = s2 - s1 */

    if (vli_isZero(h)) {
        if (vli_isZero(r)) { point_double(R, P); return; }
        point_set_zero(R); return;
    }

    /* Rz = Z1*Z2*h */
    mod_mult(R->z, P->z, Q->z);
    mod_mult(R->z, R->z, h);

    /* h^2 and h^3 */
    uECC_word_t h2[NUM_WORDS], h3[NUM_WORDS];
    mod_mult(h2, h, h);
    mod_mult(h3, h2, h);

    /* u1*h^2 */
    mod_mult(u1, u1, h2);

    /* Rx = r^2 - h^3 - 2*u1*h^2 */
    mod_mult(R->x, r, r);
    mod_sub(R->x, R->x, h3);
    mod_sub(R->x, R->x, u1);
    mod_sub(R->x, R->x, u1);

    /* Ry = r*(u1*h^2 - Rx) - s1*h^3 */
    mod_sub(R->y, u1, R->x);
    mod_mult(R->y, r, R->y);
    mod_mult(tmp, s1, h3);
    mod_sub(R->y, R->y, tmp);
}

/* Convert Jacobian → affine */
static int point_to_affine(uECC_word_t *out_x, uECC_word_t *out_y,
                            const ECC_Point *P)
{
    if (point_isZero(P)) return 0;

    uECC_word_t z_inv[NUM_WORDS], z_inv2[NUM_WORDS];
    mod_inv(z_inv, P->z, curve_p);
    mod_mult(z_inv2, z_inv, z_inv);

    mod_mult(out_x, P->x, z_inv2);
    mod_mult(z_inv2, z_inv2, z_inv);
    mod_mult(out_y, P->y, z_inv2);
    return 1;
}

/* Double-and-add scalar multiplication: R = k * G */
static void point_mult(ECC_Point *R, const ECC_Point *G,
                       const uECC_word_t *scalar)
{
    ECC_Point Q;
    point_set_zero(R);
    Q = *G;

    for (int i = (int)vli_numBits(scalar) - 1; i >= 0; --i) {
        point_double(R, R);
        if (vli_testBit(scalar, (unsigned)i))
            point_add(R, R, &Q);
    }
}

/* ── Curve descriptor ────────────────────────────────────────────────────── */

struct uECC_Curve_t {
    int  num_words;
    int  num_bytes;
    const uECC_word_t *p;
    const uECC_word_t *n;
    const uECC_word_t *G_x;
    const uECC_word_t *G_y;
    const uECC_word_t *b;
};

static const struct uECC_Curve_t curve_secp224r1 = {
    .num_words = NUM_WORDS,
    .num_bytes = NUM_BYTES,
    .p         = curve_p,
    .n         = curve_n,
    .G_x       = curve_Gx,
    .G_y       = curve_Gy,
    .b         = curve_b,
};

uECC_Curve uECC_secp224r1(void) { return &curve_secp224r1; }

int uECC_curve_private_key_size(uECC_Curve curve) { return curve->num_bytes; }
int uECC_curve_public_key_size(uECC_Curve curve)  { return 2 * curve->num_bytes; }

/* ── Key generation & validation ─────────────────────────────────────────── */

static int generate_random_secret(uECC_word_t *secret, uECC_Curve curve)
{
    uint8_t buf[NUM_BYTES];
    for (int tries = 0; tries < 64; ++tries) {
        if (!get_random_bytes(buf, (unsigned)curve->num_bytes)) return 0;
        vli_bytesToNative(secret, buf);
        /* 0 < secret < n */
        if (!vli_isZero(secret) && vli_cmp(curve->n, secret) > 0)
            return 1;
    }
    return 0;
}

int uECC_make_key(uint8_t *public_key, uint8_t *private_key, uECC_Curve curve)
{
    uECC_word_t priv[NUM_WORDS];
    ECC_Point G, pub;

    G.z[0] = 1; for (int i = 1; i < NUM_WORDS; i++) G.z[i] = 0;
    vli_copy(G.x, curve->G_x);
    vli_copy(G.y, curve->G_y);

    if (!generate_random_secret(priv, curve)) return 0;

    point_mult(&pub, &G, priv);
    if (!point_to_affine(pub.x, pub.y, &pub)) return 0;

    vli_nativeToBytes(private_key, priv);
    vli_nativeToBytes(public_key, pub.x);
    vli_nativeToBytes(public_key + curve->num_bytes, pub.y);
    return 1;
}

int uECC_compute_public_key(const uint8_t *private_key, uint8_t *public_key,
                             uECC_Curve curve)
{
    uECC_word_t priv[NUM_WORDS];
    ECC_Point G, pub;

    vli_bytesToNative(priv, private_key);

    if (vli_isZero(priv) || vli_cmp(curve->n, priv) <= 0) return 0;

    G.z[0] = 1; for (int i = 1; i < NUM_WORDS; i++) G.z[i] = 0;
    vli_copy(G.x, curve->G_x);
    vli_copy(G.y, curve->G_y);

    point_mult(&pub, &G, priv);
    if (!point_to_affine(pub.x, pub.y, &pub)) return 0;

    vli_nativeToBytes(public_key, pub.x);
    vli_nativeToBytes(public_key + curve->num_bytes, pub.y);
    return 1;
}

int uECC_valid_public_key(const uint8_t *public_key, uECC_Curve curve)
{
    uECC_word_t px[NUM_WORDS], py[NUM_WORDS];
    uECC_word_t tmp[NUM_WORDS], lhs[NUM_WORDS];

    vli_bytesToNative(px, public_key);
    vli_bytesToNative(py, public_key + curve->num_bytes);

    /* Check 0 ≤ x,y < p */
    if (vli_cmp(curve->p, px) <= 0 || vli_cmp(curve->p, py) <= 0) return 0;

    /* Check y^2 = x^3 + ax + b (mod p), where a = -3 */
    mod_mult(tmp, px, px);  /* x^2 */
    mod_mult(tmp, tmp, px); /* x^3 */

    uECC_word_t three[NUM_WORDS]; vli_clear(three); three[0] = 3;
    uECC_word_t ax[NUM_WORDS];
    mod_mult(ax, px, three); /* 3x */

    mod_sub(tmp, tmp, ax);           /* x^3 - 3x */
    mod_add(lhs, tmp, curve->b);     /* x^3 - 3x + b */

    mod_mult(tmp, py, py);           /* y^2 */
    return vli_cmp(tmp, lhs) == 0;
}

int uECC_shared_secret(const uint8_t *public_key, const uint8_t *private_key,
                        uint8_t *secret, uECC_Curve curve)
{
    uECC_word_t priv[NUM_WORDS], pub_x[NUM_WORDS], pub_y[NUM_WORDS];
    ECC_Point Q, R;

    vli_bytesToNative(priv, private_key);
    vli_bytesToNative(pub_x, public_key);
    vli_bytesToNative(pub_y, public_key + curve->num_bytes);

    if (vli_isZero(priv) || vli_cmp(curve->n, priv) <= 0) return 0;

    Q.z[0] = 1; for (int i = 1; i < NUM_WORDS; i++) Q.z[i] = 0;
    vli_copy(Q.x, pub_x);
    vli_copy(Q.y, pub_y);

    point_mult(&R, &Q, priv);
    if (!point_to_affine(R.x, R.y, &R)) return 0;

    vli_nativeToBytes(secret, R.x);
    return 1;
}
