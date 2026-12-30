#pragma once

#include "CH58x_common.h"

// startup_CH583.S enables two interrupt levels. Bit 7 selects the lower
// level on QingKe V4A. Leave both WCH radio priorities under stack control.
// The key probe and LED scan must stay peers because both update GPIO banks.
static inline void badge_timer_priorities(void)
{
    PFIC_SetPriority(TMR0_IRQn, 0x80);
    PFIC_SetPriority(TMR3_IRQn, 0x80);
}

// Read back the live configuration after BLE startup for diagnostics.
static inline int radio_can_preempt_timers(void)
{
    return (read_csr(0x804) & 2) &&
           (PFIC->IPRIOR[TMR0_IRQn] & PFIC->IPRIOR[TMR3_IRQn] & 0x80) &&
           !((PFIC->IPRIOR[BLEB_IRQn] | PFIC->IPRIOR[BLEL_IRQn]) & 0x80);
}
