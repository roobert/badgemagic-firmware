#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#include "CH58x_common.h"
#include "CH58xBLE_LIB.h"
#include "ISP583.h"
#include "hardware.h"

struct board board = { .pin = 1, .also = -1 }; // as on B1144C_260404
struct seen seen = { .advertising = true, .answer = -1 };
volatile bool key1, key2;
uint8_t *flash;

/* Time --------------------------------------------------------------------------
 * The firmware has a stack of its own. It runs until the time given to run() is over
 * and goes on from there with the next run(). */

uint64_t now;
static uint64_t until;
static ucontext_t firmware, test;
static char stack[1 << 20];
static bool in_firmware;

int fw_main(void); // main() of the firmware

static void back_to_test(void)
{
	in_firmware = false;
	swapcontext(&firmware, &test);
	in_firmware = true;
}

static void boot(void)
{
	in_firmware = true;
	fw_main();
}

void run(int ms)
{
	static bool booted;

	until = now + ms * 1000ull;
	if (!booted) {
		booted = true;
		getcontext(&firmware);
		firmware.uc_stack.ss_sp = stack;
		firmware.uc_stack.ss_size = sizeof(stack);
		makecontext(&firmware, boot, 0);
	}
	swapcontext(&test, &firmware);
}

static void tick(void)
{
	now += 1000;
	if (now % 20000 == 0)
		TMR3_IRQHandler();
}

void DelayMs(uint16_t ms)
{
	while (ms--) {
		tick();
		if (in_firmware && now >= until)
			back_to_test();
	}
}

/* The firmware ends here, the test goes on and can see why */
static void stop(int *reason)
{
	(*reason)++;
	while (in_firmware)
		back_to_test();
}

/* Pins --------------------------------------------------------------------------- */

static uint32_t pulled_up[2];

void set_pins(int port, uint32_t pins, int pin_mode)
{
	if (pin_mode == GPIO_ModeIN_PU)
		pulled_up[port] |= pins;
	else
		pulled_up[port] &= ~pins;
}

uint32_t read_pins(int port)
{
	static uint32_t noise = 1;
	uint32_t level = (pulled_up[port] | board.tied_high[port]) & ~board.tied_low[port];

	if (port == 1) {
		level |= GPIO_Pin_22;
		if (key2)
			level &= ~GPIO_Pin_22;
	}
	if (key1) {
		uint32_t pins = (port == board.port) ? 1u << board.pin : 0;
		if (port == 0 && board.also >= 0)
			pins |= 1u << board.also;
		level = board.to_supply ? (level | pins) : (level & ~pins);
	}
	noise = noise * 1103515245u + 12345u;
	return level ^ (noise >> 8 & board.noisy[port]);
}

/* Reset and power ------------------------------------------------------------------ */

void SYS_ResetExecute(void)
{
	stop(&seen.restart);
}

void reset_to_bootloader(void)
{
	stop(&seen.bootloader);
}

void reset_jump(void)
{
	seen.old_jump = true;
	stop(&seen.bootloader);
}

void poweroff(void)
{
	seen.off_with_key = key1 || key2;
	if (board.ignore_off)
		seen.power_off++;
	else
		stop(&seen.power_off);
}

void power_init(void) {}
int batt_raw(void) { return 3000; }
int batt_raw2percent(int raw) { (void)raw; return 80; }
int charging_status(void) { return board.charging; }

/* Clock ---------------------------------------------------------------------------- */

void RTC_GetTime(uint16_t *year, uint16_t *month, uint16_t *day,
		uint16_t *hour, uint16_t *minute, uint16_t *second)
{
	uint32_t s = now / 1000000;

	*year = 2020;
	*month = 1;
	*day = 1 + s / 86400;
	*hour = s / 3600 % 24;
	*minute = s / 60 % 60;
	*second = s % 60;
}

void RTC_InitTime(uint16_t year, uint16_t month, uint16_t day,
		uint16_t hour, uint16_t minute, uint16_t second)
{
	(void)year, (void)month, (void)day, (void)hour, (void)minute, (void)second;
	seen.rtc_set++;
}

/* Data flash. As in the real one, writing only clears bits and erasing always takes
 * whole pages. ----------------------------------------------------------------------- */

static void check_range(uint32_t at, uint32_t len)
{
	if (at + len > FLASH_SIZE) {
		printf("    FAILED  access to the data flash at 0x%x, %u bytes\n", at, len);
		exit(1);
	}
}

int flash_read(uint32_t at, void *to, uint32_t len)
{
	check_range(at, len);
	memcpy(to, flash + at, len);
	return 0;
}

int flash_write(uint32_t at, const void *from, uint32_t len)
{
	const uint8_t *data = from;
	int differs = 0;

	check_range(at, len);
	for (uint32_t i = 0; i < len; i++) {
		flash[at + i] &= data[i];
		differs |= flash[at + i] != data[i];
	}
	return differs;
}

int flash_erase(uint32_t at, uint32_t len)
{
	uint32_t first = at / EEPROM_PAGE_SIZE * EEPROM_PAGE_SIZE;
	uint32_t end = (at + len + EEPROM_PAGE_SIZE - 1) / EEPROM_PAGE_SIZE * EEPROM_PAGE_SIZE;

	check_range(first, end - first);
	memset(flash + first, 0xFF, end - first);
	return 0;
}

/* TMOS, the task system of the Bluetooth library ------------------------------------- */

static struct {
	pTaskEventHandlerFn handler;
	uint16_t events;
} tasks[16];
static int task_count;

static struct {
	bool on;
	uint8_t task;
	uint16_t event;
	uint64_t due, period;
} timers[64];

tmosTaskID TMOS_ProcessEventRegister(pTaskEventHandlerFn handler)
{
	tasks[task_count].handler = handler;
	return task_count++;
}

bStatus_t tmos_set_event(tmosTaskID task, tmosEvents event)
{
	if (task >= task_count)
		return 1;
	tasks[task].events |= event;
	return 0;
}

bStatus_t tmos_clear_event(tmosTaskID task, tmosEvents event)
{
	if (task >= task_count)
		return 1;
	tasks[task].events &= ~event;
	return 0;
}

static bool timer_start(tmosTaskID task, tmosEvents event, uint32_t units, bool repeat)
{
	int slot = -1;

	if (task >= task_count)
		return false;
	for (int i = 0; i < 64; i++) {
		if (timers[i].on && timers[i].task == task && timers[i].event == event) {
			slot = i;
			break;
		}
		if (!timers[i].on && slot < 0)
			slot = i;
	}
	timers[slot].on = true;
	timers[slot].task = task;
	timers[slot].event = event;
	timers[slot].due = now + units * 625ull;
	timers[slot].period = repeat ? units * 625ull : 0;
	return true;
}

BOOL tmos_start_task(tmosTaskID task, tmosEvents event, tmosTimer units)
{
	return timer_start(task, event, units, false);
}

bStatus_t tmos_start_reload_task(tmosTaskID task, tmosEvents event, tmosTimer units)
{
	return !timer_start(task, event, units, true);
}

bStatus_t tmos_stop_task(tmosTaskID task, tmosEvents event)
{
	for (int i = 0; i < 64; i++)
		if (timers[i].on && timers[i].task == task && timers[i].event == event)
			timers[i].on = false;
	return tmos_clear_event(task, event);
}

void TMOS_SystemProcess(void)
{
	for (int i = 0; i < 64; i++) {
		if (!timers[i].on || timers[i].due > now)
			continue;
		tasks[timers[i].task].events |= timers[i].event;
		if (timers[i].period)
			timers[i].due = now + timers[i].period;
		else
			timers[i].on = false;
	}

	for (int i = 0; i < task_count; i++) {
		if (!tasks[i].events)
			continue;
		uint16_t events = tasks[i].events;
		tasks[i].events = 0;
		events = tasks[i].handler(i, events);
		tasks[i].events |= events;
		return;
	}

	if (now >= until)
		back_to_test();
	else
		tick();
}

uint8_t *tmos_msg_receive(tmosTaskID task) { (void)task; return NULL; }
bStatus_t tmos_msg_deallocate(uint8_t *msg) { (void)msg; return 0; }
uint32_t tmos_rand(void) { return rand(); }
void tmos_memcpy(void *to, const void *from, uint32_t len) { memcpy(to, from, len); }
void tmos_memset(void *to, uint8_t value, uint32_t len) { memset(to, value, len); }

/* Bluetooth, USB and LEDs do nothing here. The tests hand messages and commands to the
 * firmware directly and look at its frame buffer. -------------------------------------- */

void ble_hardwareInit(void) {}
void tmos_clockInit(void) {}
void peripheral_init(void) {}
void ble_enable_advertise(void) { seen.advertising = true; }
void ble_disable_advertise(void) { seen.advertising = false; }
int legacy_registerService(void) { return 0; }
int devInfo_registerService(void) { return 0; }
int batt_registerService(void) { return 0; }
int ng_registerService(void) { return 0; }

bStatus_t ng_notify(uint8_t *value, uint8_t len)
{
	(void)len;
	seen.answer = *value;
	return 0;
}

void usb_start(void) {}
void cdc_onWrite(void (*handler)(uint8_t *, uint16_t)) { (void)handler; }
void hiddev_onWrite(void (*handler)(uint8_t *, uint16_t)) { (void)handler; }

/* What the firmware logs over USB, shown with SIM_LOG=1 */
int cdc_tx_poll(uint8_t *text, int len, uint16_t timeout)
{
	(void)timeout;
	if (getenv("SIM_LOG"))
		printf("    %8.3f  %.*s", now / 1e6, len, (char *)text);
	return 0;
}

void led_init(void) {}
void leds_releaseall(void) {}
void led_write2dcol(int column, uint16_t first, uint16_t second)
{
	(void)column, (void)first, (void)second;
}
