// Adapter between CH58xBLE_LIB and Zig std.crypto. Only one peripheral link.
#include "CH58xBLE_LIB.h"
#include "ISP583.h"
#include "provider.h"
#include "../security.h"
#include <string.h>

extern int sc_public(uint8_t *, uint8_t *);
extern int sc_shared(uint8_t *, uint8_t *, uint8_t *, uint8_t *);
extern int sc_f4(uint8_t *, uint8_t *, uint8_t *, uint8_t, uint8_t *);
extern int sc_g2(uint8_t *, uint8_t *, uint8_t *, uint8_t *, uint32_t *);
extern int sc_f5(uint8_t *, uint8_t *, uint8_t *, uint8_t, uint8_t *, uint8_t, uint8_t *, uint8_t *, uint8_t *);
extern int sc_f6(uint8_t *, uint8_t *, uint8_t *, uint8_t *, uint8_t *, uint8_t, uint8_t *, uint8_t, uint8_t *, uint8_t *);
extern void sc_derive(const uint8_t *, uint32_t, uint32_t, uint8_t *);

// Manager replaces just the zero field in the private staging file.
// Keep it in flash and force runtime reads even with whole-program optimization.
#ifndef SC_TEST
static const struct { char marker[16]; uint8_t seed[32]; } provision = {"BM-SC-SEED-V1!!!", {0}};
#else
extern uint8_t test_seed[32];
#endif
static uint32_t boot, sequence;
static uint8_t shared, checked;
#define EPOCH_BASE 0x6400u
_Static_assert(BOND_START + BOND_PAGES * EEPROM_PAGE_SIZE <= EPOCH_BASE, "overlap");
_Static_assert(EPOCH_BASE + 2 * EEPROM_PAGE_SIZE <= 0x7000, "metadata overlap");

// Alternate pages. Never discard the highest committed counter. Verify the
// next record before allowing a private key or passkey to be generated.
typedef struct { uint32_t value, inverse; } Epoch;
static int next_boot(void)
{
    Epoch pages[2], check;
    uint32_t top = 0, dest = EPOCH_BASE;
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t addr = EPOCH_BASE + i * EEPROM_PAGE_SIZE;
        if (EEPROM_READ(addr, &pages[i], sizeof(Epoch))) return -1;
        if (pages[i].value == ~pages[i].inverse && pages[i].value > top) {
            top = pages[i].value;
            dest = EPOCH_BASE + (1 - i) * EEPROM_PAGE_SIZE;
        }
    }
    if (!top && (pages[0].value != UINT32_MAX || pages[1].value != UINT32_MAX ||
                 pages[0].inverse != UINT32_MAX || pages[1].inverse != UINT32_MAX)) return -1;
    if (top == UINT32_MAX) return -1;
    Epoch next = {top + 1, ~(top + 1)};
    if (EEPROM_ERASE(dest, EEPROM_PAGE_SIZE) || EEPROM_WRITE(dest, &next, sizeof(next)) ||
        EEPROM_READ(dest, &check, sizeof(check)) || memcmp(&next, &check, sizeof(next))) return -1;
    boot = next.value;
    sequence = 0;
    return 0;
}

static void wipe(uint8_t *buf)
{
    for (unsigned i = 0; i < 32; ++i) ((volatile uint8_t *)buf)[i] = 0;
}

static const uint8_t *seed(void)
{
#ifdef SC_TEST
    return test_seed;
#else
    return provision.seed;
#endif
}

static int derive(uint8_t *out)
{
    if (!boot || sequence == UINT32_MAX) return -1;
    sc_derive(seed(), boot, ++sequence, out);
    return 0;
}

int sc_passkey(uint32_t *value)
{
    uint8_t bytes[32];
    uint32_t x;
    do {
        if (derive(bytes)) return -1;
        memcpy(&x, bytes, sizeof(x));
        wipe(bytes);
    } while (x >= 4294000000u);
    *value = x % 1000000;
    return 0;
}

static int generate_pair(uint8_t *pub, uint8_t *priv)
{
    for (int i = 0; i < 4; ++i) {
        if (derive(priv)) break;
        if (!sc_public(pub, priv)) return 0;
    }
    wipe(priv);
    return -1;
}

// Prepare the expensive public point before opening the enrollment window.
// Only retain public data and the request number. Recover the matching
// private scalar once, even if a passkey was requested between callbacks.
static uint32_t prepared;
static uint8_t public_point[64];

void sc_cancel(void) { prepared = 0; }

int sc_prepare(void)
{
    uint8_t secret[32];
    sc_cancel();
    int result = generate_pair(public_point, secret);
    wipe(secret);
    if (!result) prepared = sequence;
    return result;
}

static int key_pair(uint8_t *pub, uint8_t *priv)
{
    if (!prepared) return generate_pair(pub, priv);
    uint32_t request = prepared;
    sc_cancel();
    sc_derive(seed(), boot, request, priv);
    memcpy(pub, public_point, sizeof(public_point));
    return 0;
}

void sc_reset_link(void) { shared = checked = 0; }
int sc_verified(void) { return shared && checked; }

static int dhkey(uint8_t *x, uint8_t *y, uint8_t *key, uint8_t *out)
{
    int result = sc_shared(x, y, key, out);
    shared = result == 0;
    return result;
}

static int check_value(uint8_t *w, uint8_t *n1, uint8_t *n2, uint8_t *r,
                       uint8_t *io, uint8_t t1, uint8_t *a1, uint8_t t2, uint8_t *a2, uint8_t *out)
{
    int result = sc_f6(w, n1, n2, r, io, t1, a1, t2, a2, out);
    checked = result == 0;
    return result;
}

static gapEccCBs_t callbacks = {
    .gen_key_pair = key_pair, .gen_dhkey = dhkey, .alg_f4 = sc_f4,
    .alg_g2 = sc_g2, .alg_f5 = sc_f5, .alg_f6 = check_value
};

int sc_init(void)
{
    sc_cancel();
    boot = 0;
    uint8_t any = 0;
    for (unsigned i = 0; i < 32; ++i) any |= ((const volatile uint8_t *)seed())[i];
    if (!any) return -1;
    if (next_boot()) return -2;
    GAPBondMgr_EccInit(&callbacks);
    return 0;
}
