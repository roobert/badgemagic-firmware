#include "CH58xBLE_LIB.h"
#include "button.h"
#include <stdbool.h>

#define DEBOUNCE_HIGH_THRES (140) // 0-255, reached after 3 scans, 60 ms
#define DEBOUNCE_LOW_THRES  (110) // 0-255, the same on release
#define LONGPRESS_THRES     (25)  // Hz
#define BUTTON_SCAN_FREQ    (50)  // Hz
#define WATCHDOG_TIMEOUT    (30)  // s

static volatile void (*onePressHandler[KEY_INDEX])(void) = { NULL };
static volatile void (*longPressHandler[KEY_INDEX])(void) = { NULL };

static volatile bool onePressPending[KEY_INDEX] = { false };
static volatile bool longPressPending[KEY_INDEX] = { false };

static tmosTaskID button_task_id = INVALID_TASK_ID;

/* Restarts the badge if the main loop has not run for WATCHDOG_TIMEOUT. It starts
 * with the first watchdog_feed(), so nothing before the main loop is affected. */
static volatile uint16_t stalled;
static volatile bool watchdog_on = false;

void watchdog_feed(void)
{
	stalled = 0;
	watchdog_on = true;
}
#define BTN_PRESS (1 << 0)
#define KEY1_FOUND (1 << 1)
static uint16_t btn_task(tmosTaskID, uint16_t);

/* KEY1 is not wired the same way on every board: on the older ones it connects PA1
 * to the supply, on B1144C_260404 it connects PA1 to ground. So the firmware finds
 * out by itself and watches all pins that are not used for anything else, there may
 * be more variants. Each is read with the pull-up and with the pull-down resistor in
 * turn. An open pin follows them, one that is connected to ground or to the supply
 * does not. KEY1 is the first pin that gets connected for a moment and is released
 * again. A pin that stays connected is no key, that could be the charging cable. */
#if HW_KEY_COUNT == 4
#define SCAN_PIN_13 (0) // KEY3 and KEY4 are there
#else
#define SCAN_PIN_13 (GPIO_Pin_13)
#endif
#define SCAN_PINS_A (GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_3 | GPIO_Pin_6 | GPIO_Pin_7 \
			| GPIO_Pin_8 | GPIO_Pin_9 | SCAN_PIN_13 | GPIO_Pin_14)
#define SCAN_PINS_B (GPIO_Pin_16 | GPIO_Pin_17)
#define SCAN_STABLE (2)   // scans, a press that is long enough
#define SCAN_SETTLE (50)  // scans, 1 s to learn what a pin looks like untouched
#define SCAN_IDLE   (250) // scans, after 5 s without a change it looks like that now

static volatile uint32_t key1_mask; // 0 as long as the pin is not known
static volatile bool key1_high;     // level of the pin while the key is pressed
static void (*key1FoundHandler)(uint8_t pin, uint8_t high);

__HIGH_CODE
static uint32_t scan_read(void)
{
	return (GPIOA_ReadPort() & SCAN_PINS_A) | (GPIOB_ReadPort() & SCAN_PINS_B);
}

static void scan_pull(uint32_t pins, bool up)
{
	GPIOModeTypeDef mode = up ? GPIO_ModeIN_PU : GPIO_ModeIN_PD;
	if (pins & SCAN_PINS_A)
		GPIOA_ModeCfg(pins & SCAN_PINS_A, mode);
	if (pins & SCAN_PINS_B)
		GPIOB_ModeCfg(pins & SCAN_PINS_B, mode);
}

static void key1_use(uint32_t mask, bool high)
{
	key1_high = high;
	key1_mask = mask;
	scan_pull((SCAN_PINS_A | SCAN_PINS_B) & ~mask, true);
	scan_pull(mask, !high);
}

__HIGH_CODE
static void key1_scan(void)
{
	enum { UNKNOWN, OPEN, LOW, HIGH };
	static struct {
		uint8_t now, idle, pressed;
		uint8_t stable; // scans without a change
	} pin[18];
	static bool up; // resistor that was active since the last scan
	static uint32_t with_up, with_down;

	uint32_t pins = scan_read();
	if (up)
		with_up = pins;
	else
		with_down = pins;
	up = !up;
	scan_pull(SCAN_PINS_A | SCAN_PINS_B, up);

	for (int i = 0; i < 18; i++) {
		uint32_t mask = 1UL << i;
		if (!(mask & (SCAN_PINS_A | SCAN_PINS_B)))
			continue;

		uint8_t now = OPEN;
		if (with_up & with_down & mask)
			now = HIGH;
		else if (!((with_up | with_down) & mask))
			now = LOW;

		if (now != pin[i].now) {
			pin[i].now = now;
			pin[i].stable = 0;
		} else if (pin[i].stable < SCAN_IDLE) {
			pin[i].stable++;
		}

		if (pin[i].stable == SCAN_IDLE
				|| (pin[i].idle == UNKNOWN && pin[i].stable == SCAN_SETTLE)) {
			pin[i].idle = now;
			pin[i].pressed = UNKNOWN;
		} else if (pin[i].idle != UNKNOWN && pin[i].stable == SCAN_STABLE
				&& now != OPEN && now != pin[i].idle) {
			pin[i].pressed = now;
		}

		if (pin[i].pressed != UNKNOWN && now == pin[i].idle) {
			key1_use(mask, pin[i].pressed == HIGH);
			pin[i].pressed = UNKNOWN;
			if (button_task_id != INVALID_TASK_ID)
				tmos_set_event(button_task_id, KEY1_FOUND);
			return;
		}
	}
}

// Pin from the stored configuration, anything else than a valid one starts the search
void btn_key1_set(uint8_t pin, uint8_t high)
{
#ifdef KEY1_ACTIVE_LOW
	// Explicit upstream wiring overrides probing and any saved pin.
	key1_use(KEY1_DEFAULT_PIN, false);
	return;
#endif
	if (pin < 32 && ((1UL << pin) & (SCAN_PINS_A | SCAN_PINS_B)))
		key1_use(1UL << pin, high != 0);
	else
		key1_mask = 0;
}

void btn_onKey1Found(void (*handler)(uint8_t pin, uint8_t high))
{
	key1FoundHandler = handler;
}

static void key1_report(void)
{
	uint8_t pin = 0;
	if (!key1_mask)
		return;
	while (!(key1_mask >> pin & 1))
		pin++;
	if (key1FoundHandler)
		key1FoundHandler(pin, key1_high);
}

bool btn_key1_known(void)
{
	return key1_mask != 0;
}

// Before the badge goes off: let KEY1 wake it up again. PB16 and PB17 can not do that.
void btn_key1_wakeup(void)
{
	uint32_t pin = key1_mask ? key1_mask : KEY1_DEFAULT_PIN;
	bool high = key1_mask ? key1_high : true;

	// All of these have a pull-up now. One that is low anyway gets a pull-down
	// instead, so that no current flows
	DelayMs(1);
	scan_pull(~scan_read() & (SCAN_PINS_A | SCAN_PINS_B) & ~pin, false);
	scan_pull(pin, !high);
	DelayMs(1);
	if (pin & SCAN_PINS_A)
		GPIOA_ITModeCfg(pin, high ? GPIO_ITMode_RiseEdge : GPIO_ITMode_FallEdge);
}

__HIGH_CODE
int isPressed(int key)
{
	if (key != LEARNED_KEY)
		return !GPIOB_ReadPortPin(KEY2_PIN);
	if (!key1_mask)
		return 0;
	return ((scan_read() & key1_mask) != 0) == key1_high;
}

void btn_init()
{
	GPIOB_ModeCfg(KEY2_PIN, GPIO_ModeIN_PU);

	TMR3_TimerInit(FREQ_SYS/BUTTON_SCAN_FREQ);
	TMR3_ITCfg(ENABLE, TMR0_3_IT_CYC_END);
	PFIC_EnableIRQ(TMR3_IRQn);
}

void btn_init_task(void)
{
	button_task_id = TMOS_ProcessEventRegister(btn_task);
}

void btn_onOnePress(int key, void (*handler)(void))
{
	if (key >= KEY_INDEX) return;
	onePressHandler[key] = handler;
}

void btn_onLongPress(int key, void (*handler)(void))
{
	if (key >= KEY_INDEX) return;
	longPressHandler[key] = handler;
}

void btn_tick(void)
{
	for (int i = 0; i < KEY_INDEX; i++) {
		if (onePressPending[i]) {
			onePressPending[i] = false;
			if (onePressHandler[i]) onePressHandler[i]();
		}
		if (longPressPending[i]) {
			longPressPending[i] = false;
			if (longPressHandler[i]) longPressHandler[i]();
		}
	}
}

// What was pressed so far does not count. A key that is still held does nothing until it
// is released.
void btn_ignore(void)
{
	for (int i = 0; i < KEY_INDEX; i++) {
		onePressPending[i] = false;
		longPressPending[i] = false;
	}
}

static uint16_t btn_task(tmosTaskID id, uint16_t events)
{

	if(events & SYS_EVENT_MSG) {
		uint8 *pMsg = tmos_msg_receive(button_task_id);
		if(pMsg != NULL)
		{
			tmos_msg_deallocate(pMsg);
		}
		return (events ^ SYS_EVENT_MSG);
	}

	if (events & KEY1_FOUND) {
		key1_report();
		return (events ^ KEY1_FOUND);
	}

	if (events & BTN_PRESS) {
		btn_tick();
		return (events ^ BTN_PRESS);
	}

	return events;
}


__HIGH_CODE
static int debounce(int key, int is_press)
{
	static int y[KEY_INDEX], flag[KEY_INDEX];
	if (key >= KEY_INDEX) return 0;
	
	// RC filter
	y[key] -=  y[key] >> 2;
	y[key] += is_press ? 0x3F : 0;

	// Schmitt trigger
	if ((y[key] > DEBOUNCE_HIGH_THRES) && (flag[key] == 0))
		flag[key] = 1;
	if ((y[key] < DEBOUNCE_LOW_THRES) && (flag[key] == 1))
		flag[key] = 0;

	return flag[key];
}

static volatile int hold[KEY_INDEX];

// Time the key has been held for in ms. Counted by the timer, so it is right even
// if the main loop was busy in between
int btn_held(int key)
{
	return key < KEY_INDEX ? hold[key] * (1000 / BUTTON_SCAN_FREQ) : 0;
}

__HIGH_CODE
static void check(int k)
{
	static int is_longpress[KEY_INDEX];
	if (k >= KEY_INDEX) return; // TODO: assert instead

	if (debounce(k, isPressed(k))) {
		hold[k]++;
		if (hold[k] >= LONGPRESS_THRES && is_longpress[k] == 0) {
			is_longpress[k] = 1;
			longPressPending[k] = true;
			if (button_task_id != INVALID_TASK_ID) {
				tmos_set_event(button_task_id, BTN_PRESS);
			}
		}
	} else {
		if (hold[k] > 0 && hold[k] < LONGPRESS_THRES) {
			onePressPending[k] = true;
			if (button_task_id != INVALID_TASK_ID) {
				tmos_set_event(button_task_id, BTN_PRESS);
			}
		}
		is_longpress[k] = 0;
		hold[k] = 0;
	}
}

__HIGH_CODE
static void check_keys()
{
	if (!key1_mask)
		key1_scan();
	for (int k=0; k<KEY_INDEX; k++) {
		check(k);
	}
}

__INTERRUPT
__HIGH_CODE
void TMR3_IRQHandler(void)
{
	if (TMR3_GetITFlag(TMR0_3_IT_CYC_END)) {		
		check_keys();
		if (watchdog_on && ++stalled > WATCHDOG_TIMEOUT * BUTTON_SCAN_FREQ)
			SYS_ResetExecute();
		TMR3_ClearITFlag(TMR0_3_IT_CYC_END);
	}
}
