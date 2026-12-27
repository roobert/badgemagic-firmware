#include <stddef.h>

#include "offlog.h"
#include "power.h"

#include "ISP583.h"

// In a page of its own, next to the high score
#define OFFLOG_EEPROM_OFFSET (0x7C00)
#define OFFLOG_ENTRIES (EEPROM_PAGE_SIZE / (int)sizeof(offlog_entry_t))

bool offlog_read(int index, offlog_entry_t *entry)
{
	if (index < 0 || index >= OFFLOG_ENTRIES)
		return false;
	EEPROM_READ(OFFLOG_EEPROM_OFFSET + index * sizeof(*entry), entry, sizeof(*entry));
	if (entry->what != (uint8_t)~entry->check)
		return false;
	return index == 0 ? entry->what == OFFLOG_OFF
			: entry->what == OFFLOG_WOKEN || entry->what == OFFLOG_ON;
}

static int count(offlog_entry_t *last)
{
	offlog_entry_t entry;
	int n = 0;

	while (offlog_read(n, &entry)) {
		*last = entry;
		n++;
	}
	return n;
}

bool offlog_is_off(void)
{
	offlog_entry_t last;

	return count(&last) && last.what != OFFLOG_ON;
}

void offlog_add(uint8_t what, uint8_t keys)
{
	offlog_entry_t last, entry = {
		.what = what,
		.reset = reset_reason(),
		.keys = keys,
		.check = ~what,
		.seconds = what == OFFLOG_OFF ? 0 : off_seconds(),
	};
	int n = 0;

	if (what == OFFLOG_OFF)
		EEPROM_ERASE(OFFLOG_EEPROM_OFFSET, EEPROM_PAGE_SIZE);
	else
		n = count(&last);
	// Only being switched on is worth the last place. And nothing is erased while the
	// badge is off, however often something wakes it up
	if (n < OFFLOG_ENTRIES - (what == OFFLOG_WOKEN))
		EEPROM_WRITE(OFFLOG_EEPROM_OFFSET + n * sizeof(entry), &entry, sizeof(entry));
}

void switch_off(void)
{
	offlog_add(OFFLOG_OFF, 0);
	poweroff(false);
}
