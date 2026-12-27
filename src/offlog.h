#ifndef __OFFLOG_H__
#define __OFFLOG_H__

#include <stdbool.h>
#include <stdint.h>

/* Once the badge is switched off it stays off until somebody holds a key, whatever else
 * wakes it up or resets it. So it has to remember that it is off. That is what this log
 * in the data flash is for, it also tells what woke the badge up. It starts anew every
 * time the badge is switched off. */

enum offlog_what {
	OFFLOG_OFF = 0xA1,   // switched off, always the first entry
	OFFLOG_WOKEN = 0xA2, // woken up, but no key was held
	OFFLOG_ON = 0xA3,    // switched on
};

// Keys that were pressed when the badge woke up
#define OFFLOG_KEY1 (1 << 0)
#define OFFLOG_KEY2 (1 << 1)

typedef struct {
	uint8_t what;
	uint8_t reset;    // RB_RESET_FLAG, 0 after sleeping although the datasheet says 5
	uint8_t keys;
	uint8_t check;    // ~what, there may be anything in the flash
	uint32_t seconds; // since it was switched off
} offlog_entry_t;

bool offlog_is_off(void);
void offlog_add(uint8_t what, uint8_t keys);
bool offlog_read(int index, offlog_entry_t *entry);

void switch_off(void); // does not return

#endif /* __OFFLOG_H__ */
