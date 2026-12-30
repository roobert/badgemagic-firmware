/* The badge around the firmware: time, keys, pins, tasks, data flash and clock */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Lets the firmware run for that long. It does not run at any other time, so what a
 * test does in between takes no time at all. */
void run(int ms);
extern uint64_t now; // us

/* The keys. KEY2 always connects PB22 to ground, KEY1 is wired as given in board. */
extern volatile bool key1, key2;

extern struct board {
	int port, pin;       // of KEY1, port 0 is PA and 1 is PB
	bool to_supply;      // KEY1 connects the pin to the supply instead of ground
	int also;            // another pin of PA that KEY1 connects too, or -1
	uint32_t tied_high[2], tied_low[2]; // pins that are connected to a level anyway
	uint32_t noisy[2];   // pins that read something else every time
	bool charging;
	bool ignore_off;     // keep running after a power off, for the random test
	uint32_t off_seconds; // that the badge was off, before this start
	uint8_t reset;       // kind of the last reset, 5 is waking up after OFF
} board;

/* What the firmware did to the hardware */
extern struct seen {
	int restart, bootloader, power_off;
	bool old_jump;       // went to the bootloader by jumping to address 0
	bool off_with_key;   // a key was down at the power off
	uint32_t off_irqs;   // interrupts that were still enabled then
	bool usb;            // started
	int rtc_set;
	bool advertising;
	int answer;          // to the last command, -1 for none
	uint8_t data[20];    // that came with the answer
	int data_len;
	int no_task;         // calls for a task that does not exist (yet)
} seen;

/* What the pins look like at the moment. For port 0 is PA and 1 is PB. */
extern struct pins {
	uint32_t up, down;     // have a resistor to the supply or to ground
	uint32_t fall, rise;   // wake the badge up at that edge
} pins[2];

/* The data flash. It keeps its content when a test restarts the badge. */
#define FLASH_SIZE (0x8000)
extern uint8_t *flash;

/* Called every 20 ms of simulated time. Calling it from a test means that the main
 * loop is busy meanwhile. */
void TMR3_IRQHandler(void);
// Display tests advance one 250 us timer tick explicitly.
void TMR0_IRQHandler(void);
