// QEMU virt smoke test for the exact RV32 provider object linked into the badge.
// The host unit tests exercise the full Bluetooth vectors. Here we also measure
// the worst stack watermark of these calls, excluding controller callbacks.
#include <stdint.h>
#include <string.h>
extern int sc_public(uint8_t *, uint8_t *);
extern int sc_shared(uint8_t *, uint8_t *, uint8_t *, uint8_t *);
extern void sc_derive(const uint8_t *, uint32_t, uint32_t, uint8_t *);
extern int sc_f4(uint8_t *, uint8_t *, uint8_t *, uint8_t, uint8_t *);

asm(".section .start,\"ax\"\n.global _start\n_start:\n"
    "li sp,0x80100000\n"
    "li t0,0x800fc000\nli t1,0xa5a5a5a5\n"
    "1: sw t1,0(t0)\naddi t0,t0,4\nbltu t0,sp,1b\n"
    "call exercise\n"
    "li sp,0x80200000\ncall finish\n.text\n");

static uint8_t first[32], second[32], pub[64], peer[64], a[32], b[32], tag[16];

int exercise(void)
{
    static const uint8_t sample[32] = {1,2,3,4};
    sc_derive(sample, 1, 1, first);
    sc_derive(sample, 1, 2, second);
    if (!memcmp(first,second,32) || sc_public(pub,first) || sc_public(peer,second) ||
        sc_shared(pub,pub+32,second,a) || sc_shared(peer,peer+32,first,b) ||
        memcmp(a,b,32) || sc_f4(pub,peer,a,0,tag)) return 1;
    return 0;
}

void finish(int error)
{
    volatile uint32_t *p = (volatile uint32_t *)0x800fc000;
    while ((uintptr_t)p < 0x80100000 && *p == 0xa5a5a5a5) ++p;
    unsigned used = 0x80100000 - (uintptr_t)p;
    volatile uint8_t *uart = (volatile uint8_t *)0x10000000;
    for (unsigned place = 10000; place; place /= 10)
        *uart = '0' + used / place % 10;
    *uart = '\n';
    *(volatile uint32_t *)0x100000 = error || used > 5000 ? 0x13333 : 0x5555;
    for (;;) {}
}
