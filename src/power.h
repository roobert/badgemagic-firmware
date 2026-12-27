#ifndef __RESET_H__
#define __RESET_H__

#include <stdbool.h>
#include <stdint.h>

#define CHARGE_STT_PIN      GPIO_Pin_0 // PA0

static inline void reset_jump()
{
	asm volatile("j 0x00");
}

void reset_to_bootloader(void);
void power_init();
void poweroff(bool again); // again: it was off and did not start
uint8_t reset_reason(void);
uint32_t off_seconds(void);
int batt_raw();
int charging_status();
int batt_raw2percent(int r);

#endif /* __RESET_H__ */
