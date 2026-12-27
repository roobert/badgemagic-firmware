/* Included in front of every source file of the firmware */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* The heap of the badge, see heap_badge.c and heap_guard.c */
void *fw_malloc(size_t size);
void *fw_calloc(size_t count, size_t size);
void *fw_realloc(void *old, size_t size);
void fw_free(void *block);
#define malloc fw_malloc
#define calloc fw_calloc
#define realloc fw_realloc
#define free fw_free

/* Instead of src/power.h, which has RISC-V assembly in it */
#define __RESET_H__
#define CHARGE_STT_PIN GPIO_Pin_0
void reset_jump(void);
void reset_to_bootloader(void);
void power_init(void);
void poweroff(bool again);
uint8_t reset_reason(void);
uint32_t off_seconds(void);
int batt_raw(void);
int charging_status(void);
int batt_raw2percent(int raw);

#define main fw_main
