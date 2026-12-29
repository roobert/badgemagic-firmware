#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#include "CH58x_common.h"
#include "CH58xBLE_LIB.h"
#include "ISP583.h"
#include "hardware.h"
#include "ble/bonds.h"

struct board board = { .pin = 1, .also = -1, .reset = 5 }; // as on B1144C_260404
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

struct pins pins[2];
uint16_t R16_PA_INT_EN, R16_PB_INT_EN, R16_PB_INT_IF, pin_remap;

void set_pins(int port, uint32_t which, int pin_mode)
{
	which &= port ? 0xFFFFFF : 0xFFFF; // there are no more
	pins[port].up &= ~which;
	pins[port].down &= ~which;
	if (pin_mode == GPIO_ModeIN_PU)
		pins[port].up |= which;
	else if (pin_mode == GPIO_ModeIN_PD)
		pins[port].down |= which;
}

uint32_t read_pins(int port)
{
	static uint32_t noise = 1;
	uint32_t level = (pins[port].up | board.tied_high[port]) & ~board.tied_low[port];

	if (port == 0 && board.charging)
		level &= ~GPIO_Pin_0; // the charger tells that way
	if (port == 1) {
		level |= GPIO_Pin_22;
		if (key2)
			level &= ~GPIO_Pin_22;
	}
	if (key1) {
		uint32_t connected = (port == board.port) ? 1u << board.pin : 0;
		if (port == 0 && board.also >= 0)
			connected |= 1u << board.also;
		level = board.to_supply ? (level | connected) : (level & ~connected);
	}
	noise = noise * 1103515245u + 12345u;
	return level ^ (noise >> 8 & board.noisy[port]);
}

/* PA0 to PA15 and PB0 to PB15 have an interrupt. The ones of PB8 and PB9 can be used for
 * PB22 and PB23 instead. */
void set_interrupt(int port, uint32_t which, int edge)
{
	uint16_t *enabled = port ? &R16_PB_INT_EN : &R16_PA_INT_EN;

	*enabled |= which;
	if (port == 1)
		*enabled |= (which & (GPIO_Pin_22 | 1u << 23)) >> 14;
	pins[port].fall &= ~which;
	pins[port].rise &= ~which;
	if (edge == GPIO_ITMode_FallEdge)
		pins[port].fall |= which;
	else
		pins[port].rise |= which;
}

/* Leaves only the edges that do wake the badge up */
static void apply_interrupts(void)
{
	uint32_t a = R16_PA_INT_EN, b = R16_PB_INT_EN;

	if (pin_remap & RB_PIN_INTX)
		b = (b & ~(3u << 8)) | (b & 3u << 8) << 14;
	if (!(wakeup_sources & RB_SLP_GPIO_WAKE))
		a = b = 0;
	pins[0].fall &= a;
	pins[0].rise &= a;
	pins[1].fall &= b;
	pins[1].rise &= b;
}

/* Reset and power ------------------------------------------------------------------ */

uint32_t enabled_irqs;
uint8_t wakeup_sources, R8_RST_WDOG_CTRL;
uint16_t R16_INT32K_TUNE;

void SYS_ResetExecute(void)
{
	stop(&seen.restart);
}

/* Ends every access to a protected register, one of them is the reset */
void sys_safe_access_disable(void)
{
	if (R8_RST_WDOG_CTRL & RB_SOFTWARE_RESET)
		stop(R16_INT32K_TUNE == 0xFFFF ? &seen.bootloader : &seen.restart);
}

void reset_jump(void)
{
	seen.old_jump = true;
	stop(&seen.bootloader);
}

void LowPower_Shutdown(uint8_t keep)
{
	(void)keep;
	apply_interrupts();
	seen.off_with_key = key1 || key2;
	seen.off_irqs = enabled_irqs;
	if (board.ignore_off)
		seen.power_off++;
	else
		stop(&seen.power_off);
}

uint8_t reset_status(void)
{
	return 0x40 | board.reset; // there are other things in this register too
}

/* Clock, it goes on while the badge is off ------------------------------------------ */

uint32_t rtc_count(void)
{
	return board.off_seconds + now / 1000000;
}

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

/* On the badge nobody knows what happens then, before the Bluetooth stack has started
 * there is not even a list of tasks */
static bool exists(tmosTaskID task)
{
	if (task < task_count)
		return true;
	seen.no_task++;
	return false;
}

bStatus_t tmos_set_event(tmosTaskID task, tmosEvents event)
{
	if (!exists(task))
		return 1;
	tasks[task].events |= event;
	return 0;
}

bStatus_t tmos_clear_event(tmosTaskID task, tmosEvents event)
{
	if (!exists(task))
		return 1;
	tasks[task].events &= ~event;
	return 0;
}

static bool timer_start(tmosTaskID task, tmosEvents event, uint32_t units, bool repeat)
{
	int slot = -1;

	if (!exists(task))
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
uint32_t TMOS_GetSystemClock(void) { return now / 625; }
uint32_t tmos_rand(void) { return rand(); }
void tmos_memcpy(void *to, const void *from, uint32_t len) { memcpy(to, from, len); }
void tmos_memset(void *to, uint8_t value, uint32_t len) { memset(to, value, len); }

/* Bluetooth, USB and LEDs do nothing here. The tests hand messages and commands to the
 * firmware directly and look at its frame buffer. -------------------------------------- */

int ble_hardwareInit(void) { return 0; }
void tmos_clockInit(void) {}
void peripheral_init(void) { bonds_init(); }
int ble_advertising(void) { return seen.advertising; }
void ble_enable_advertise(void) { seen.advertising = true; }
void ble_disable_advertise(void) { seen.advertising = false; }
int legacy_registerService(void) { return 0; }
int devInfo_registerService(void) { return 0; }
int batt_registerService(void) { return 0; }
int ng_registerService(void) { return 0; }

bStatus_t ng_notify(uint8_t *value, uint8_t len)
{
	if (len == 1) {
		seen.answer = *value;
	} else {
		memcpy(seen.data, value, len);
		seen.data_len = len;
	}
	return 0;
}

void usb_start(void) { seen.usb = true; }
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

// Exercise the real bond callbacks with synthetic WCH events.
uint8_t simulated_flags, simulated_pair_mode;
uint32_t simulated_key;
unsigned simulated_erases;
uint8_t test_seed[32] = {1};
gapEccCBs_t *simulated_ecc;
void GAPBondMgr_EccInit(gapEccCBs_t *cb) { simulated_ecc = cb; }
bStatus_t GAPBondMgr_GetParameter(uint16_t param, void *value)
{
    if (param != GAPBOND_BOND_COUNT) return INVALIDPARAMETER;
    *(uint8_t *)value = (simulated_flags & LINK_BOUND) != 0;
    return SUCCESS;
}

uint8_t linkDB_State(uint16_t handle, uint8_t flag)
{
    return simulated_flags & flag;
}

bStatus_t GAPRole_TerminateLink(uint16_t handle)
{
    simulated_flags = 0;
    return SUCCESS;
}

bStatus_t GAPBondMgr_SetParameter(uint16_t param, uint8_t len, void *value)
{
    if (param == GAPBOND_PERI_SC_PROTECTION && *(uint8_t *)value && !simulated_ecc)
        return bleNoResources;
    if (param == GAPBOND_PERI_PAIRING_MODE)
        simulated_pair_mode = *(uint8_t *)value;
    if (param == GAPBOND_ERASE_ALLBONDS)
        ++simulated_erases;
    return SUCCESS;
}

bStatus_t GAPBondMgr_PasscodeRsp(uint16_t handle, uint8_t status, uint32_t key)
{
    simulated_key = status == SUCCESS ? key : 0;
    return SUCCESS;
}
