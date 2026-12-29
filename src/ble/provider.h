#pragma once
#include <stdint.h>
int sc_init(void);
int sc_passkey(uint32_t *value);
void sc_reset_link(void);
int sc_verified(void);
