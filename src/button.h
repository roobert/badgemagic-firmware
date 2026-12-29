#ifndef __BUTTON_H__
#define __BUTTON_H__

#include <stdbool.h>
#include "CH58x_common.h"

enum keys {
	KEY1 = 0,
	KEY2,
	KEY3,
	KEY4,
	KEY_INDEX,
};

#define KEY2_PIN (GPIO_Pin_22) // PB

// PB22 remains the physical boot pin even when the menu controls swap.
#ifdef SWAP_KEYS
#define BOOT_KEY KEY1
#define LEARNED_KEY KEY2
#else
#define BOOT_KEY KEY2
#define LEARNED_KEY KEY1
#endif

/* The pin of KEY1 is found out at run time, see button.c. Numbers up to 15 are PA,
 * 16 and 17 are PB. */
#define KEY1_UNKNOWN (0xFF)
#define KEY1_DEFAULT_PIN (GPIO_Pin_1) // PA, active high, on the older boards

int isPressed(int key);
int btn_held(int key);
void btn_key1_set(uint8_t pin, uint8_t high);
void btn_onKey1Found(void (*handler)(uint8_t pin, uint8_t high));
bool btn_key1_known(void);
void btn_key1_wakeup(void);

void btn_onOnePress(int key, void (*handler)(void));
void btn_onLongPress(int key, void (*handler)(void));
void btn_init();
void btn_init_task(void);
void btn_tick(void);
void btn_ignore(void);
void watchdog_feed(void);

#endif /* __BUTTON_H__ */
