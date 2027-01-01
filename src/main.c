#include "CH58x_common.h"
#include "CH58x_sys.h"
#include "CH58xBLE_LIB.h"

#include "leddrv.h"
#include "interrupts.h"
#include "button.h"
#include "bmlist.h"
#include "resource.h"
#include "animation.h"
#include "font.h"
#include "font3x5.h"
#if HW_KEY_COUNT == 4
#include "auxbtn.h"
#endif
#if BADGE_GAMES
#include "game.h"
#include "flappy.h"
#include "pong.h"
#endif

#include "power.h"
#include "offlog.h"
#include "data.h"
#include "config.h"
#include "debug.h"

#include "ble/setup.h"
#include "ble/profile.h"

#ifdef OTA_ENABLED
#include "ble/ota.h"
#endif

#include "usb/usb.h"
#include "legacyctrl.h"
#include "ngctrl.h"
#include "security.h"

#ifdef OTA_ENABLED
// Image validity marker — IAP checks this to confirm valid firmware
const uint32_t Address = 0xFFFFFFFF;
__attribute__((aligned(4))) uint32_t Image_Flag __attribute__((section(".ImageFlag"))) = (uint32_t)&Address;

// Current image slot tracker
unsigned char CurrImageFlag = 0xff;

// Whether ota_confirm_boot() has run this session, to avoid duplicate writes
static uint8_t ota_confirmed = 0;
static uint8_t ota_display_active = 0;

static void ReadImageFlag(void)
{
	OTADataFlashInfo_t p_image_flash;
	EEPROM_READ(OTA_DATAFLASH_ADD, &p_image_flash, 4);
	CurrImageFlag = p_image_flash.ImageFlag;
	if((CurrImageFlag != IMAGE_A_FLAG) && (CurrImageFlag != IMAGE_B_FLAG))
		CurrImageFlag = IMAGE_A_FLAG;
}

/*********************************************************************
 * @fn      ota_confirm_boot
 *
 * @brief   Marks the current boot as confirmed-good, per the direct-xip
 *          revert scheme (see src/ble/ota.h, modeled after MCUboot's
 *          revert mechanism: docs.mcuboot.com/design.html#direct-xip-ram-load-revert).
 *
 *          IAP sets BootPending before jumping into this slot. If APP
 *          never reaches this call before the next reset, IAP treats
 *          the previous boot as failed and reverts to the other slot.
 *
 *          Only writes to flash if not already confirmed, to avoid
 *          unnecessary EEPROM wear on every boot.
 *
 * @return  none
 *********************************************************************/
static void ota_confirm_boot(void)
{
	OTADataFlashInfo_t info;
	EEPROM_READ(OTA_DATAFLASH_ADD, (uint32_t *)&info, sizeof(info));

	if (info.BootOK == BOOT_MARK_CONFIRMED) {
		return; // already confirmed, nothing to do
	}

	uint8_t r_st, e_st, w_st;
	uint8_t block_buf[16];

	r_st = EEPROM_READ(OTA_DATAFLASH_ADD, (uint32_t *)&block_buf[0], 4);
	e_st = EEPROM_ERASE(OTA_DATAFLASH_ADD, EEPROM_PAGE_SIZE);

	info.BootOK      = BOOT_MARK_CONFIRMED;
	info.BootPending = BOOT_MARK_UNCONFIRMED; // clear pending flag too

	tmos_memcpy(block_buf, &info, sizeof(info));
	w_st = EEPROM_WRITE(OTA_DATAFLASH_ADD, (uint32_t *)&block_buf[0], 4);

	PRINT("ota_confirm_boot: flag=%02x ok=%02x r=%02x e=%02x w=%02x\n",
		info.ImageFlag, info.BootOK, r_st, e_st, w_st);
}
#endif // OTA_ENABLED

#define NEXT_STATE(v, min, max) \
				(v)++; \
				if ((v) >= (max)) \
					(v) = (min)

enum MODES {
	MENU = 0,
    NORMAL,
    DOWNLOAD,
    CLOCK,
	GAME,
	POWER_OFF,
    MODES_COUNT,
};

static int menu_cursor=0;
static bool main_menu_visible; // MENU also covers the clock and other submenus
#define ANI_BASE_SPEED_T      (200000) // uS
#define ANI_MARQUE_SPEED_T    (100000) // uS
#define ANI_FLASH_SPEED_T     (500000) // uS
#define SCAN_BOOTLD_BTN_SPEED_T         (200000) // uS
#define MENU_IDLE_T           (10000000) // uS
#define ANI_SPEED_STRATEGY(speed_level) \
				(ANI_BASE_SPEED_T - ((speed_level) \
				* ANI_BASE_SPEED_T / 8))

#define ANI_NEXT_STEP       (1 << 0)
#define ANI_MARQUE          (1 << 1)
#define ANI_FLASH           (1 << 2)
#define SCAN_BOOTLD_BTN     (1 << 3)
#define STREAM_CHANGED      (1 << 4)
#define CLOCK_TICK          (1 << 5)
#define STOPWATCH_TICK  	(1 << 6)
#define BLE_OFF_DONE 		(1 << 7)
#define MENU_IDLE           (1 << 8)
#define BT_REFRESH          (1 << 9)
static int bt_menu, showing_code;
static void bt_refresh(void);
static void bt_stop(void);

#if BADGE_CLOCK
typedef enum {
    SW_STOPPED,
    SW_RUNNING,
} sw_state_t;

static sw_state_t sw_state = SW_STOPPED;
static uint32_t sw_centiseconds = 0;
#endif

static tmosTaskID common_taskid = INVALID_TASK_ID ;

volatile uint16_t fb[LED_COLS] = {0};
volatile int mode, is_play_sequentially = 1;

// A stream belongs to the connection. Only Play displays its latest frame.
static bool streaming_enabled;
static uint16_t stream_frame[LED_COLS];

static void enter_play(void);
static void menu_idle_start();
static void menu_idle_stop();
static void draw_menu(void);
static void disp_menu();
static void menu_up();
static void menu_down();
#if BADGE_CLOCK
static void disp_clock(void);
static void disp_stopwatch(void);
static void enter_clock_submenu(void);
#endif
void return_to_menu();
static void reload_bmlist(void);
#if BADGE_GAMES
static void enter_games_submenu(void);
#endif
static void enter_bluetooth_menu(void);

static void bm_transition()
{
	if (is_play_sequentially) {
		is_play_sequentially = 0;
		bmlist_gohead();
		return;
	}

	bmlist_current()->anim_step = 0;
	bmlist_gonext();
	if (bmlist_current() == bmlist_head()) {
		is_play_sequentially = 1;
		return;
	}
}

void load_bmlist()
{
	data_legacy_t header;
	data_get_header(&header);
	if (memcmp(header.header, "wang", 5))
		return; // There is no bitmap stored in flash
	if (bigendian16_sum(header.sizes, 8) > LEGACY_MAX_CHUNKS)
		return; // Would not fit into RAM

	bm_t *curr_bm = bmlist_current();
	int loaded = 0;

	// Nothing is drawn while this runs, so the new bitmaps can take the place of
	// the old ones
	bm_ram_reset();

	for (int i=0; i<8; i++) {
		bm_t *bm = flash2newbm(i);
		if (bm == NULL)
			continue;
		bmlist_append(bm);
		loaded++;
	}
	if (loaded == 0) {
		bm_t *blank = bm_new(LED_COLS); // an empty message clears the display
		if (!blank)
			return;
		bmlist_append(blank);
	}
	bmlist_gonext();

	bmlist_drop(curr_bm);
}

static uint16_t common_tasks(tmosTaskID task_id, uint16_t events)
{
	static int marque_step, flash_step;

	if(events & SYS_EVENT_MSG) {
		uint8 *pMsg = tmos_msg_receive(common_taskid);
		if(pMsg != NULL)
		{
			tmos_msg_deallocate(pMsg);
		}
		return (events ^ SYS_EVENT_MSG);
	}

	// A timer can already be queued when Play switches sources or closes.
	if (mode != NORMAL || streaming_enabled)
		events &= ~(ANI_NEXT_STEP | ANI_MARQUE | ANI_FLASH);

	if (events & STREAM_CHANGED) {
		// Do any flash reads here, outside the Bluetooth callback.
		if (mode == NORMAL)
			enter_play();
		else if (main_menu_visible)
			draw_menu(); // don't restart the idle timer
		return events ^ STREAM_CHANGED;
	}

	if(events & ANI_NEXT_STEP) {

		static int (*animations[])(bm_t *bm, uint16_t *fb) = {
			ani_scroll_left,
			ani_scroll_right,
			ani_scroll_up,
			ani_scroll_down,
			ani_fixed,
			ani_animation,
			ani_snowflake,
			ani_picture,
			ani_laser
		};

		bm_t *bm = bmlist_current();
		if (animations[LEGACY_GET_ANIMATION(bm->modes)])
			if (animations[LEGACY_GET_ANIMATION(bm->modes)](bm, fb) == 0
				&& is_play_sequentially) {
				bm->anim_step = 0;
				bmlist_gonext();
			}
		if (bm->is_flash) {
			ani_flash(bm, fb, flash_step);
		}
		if (bm->is_marquee) {
			ani_marque(bm, fb, marque_step);
		}

		uint32_t t = ANI_SPEED_STRATEGY(LEGACY_GET_SPEED(bm->modes));
		tmos_start_task(common_taskid, ANI_NEXT_STEP, t / 625);

		return events ^ ANI_NEXT_STEP;
	}

	if (events & ANI_MARQUE) {
		bm_t *bm = bmlist_current();
		marque_step++;
		if (bm->is_marquee) {
			ani_marque(bm, fb, marque_step);
		}

		return events ^ ANI_MARQUE;
	}

	if (events & SCAN_BOOTLD_BTN) {
		// Survives the reset. Still set with the key held all along means that
		// the first way did not lead into the bootloader
#ifdef __riscv
		static __attribute__((section(".noinit"))) uint32_t tried;
#else
		static uint32_t tried;
#endif
		if (!btn_held(BOOT_KEY))
			tried = 0;
		if (btn_held(BOOT_KEY) > 2200) {
			if (tried != 0xB0071DAD) {
				tried = 0xB0071DAD;
				reset_to_bootloader();
			}
			tried = 0;
			reset_jump();
		}

		return events ^ SCAN_BOOTLD_BTN;
	}

	if (events & ANI_FLASH) {
		bm_t *bm = bmlist_current();
		flash_step++;

		if (bm->is_flash) {
			ani_flash(bm, fb, flash_step);
		}
		if (bm->is_marquee) {
			ani_marque(bm, fb, marque_step);
		}

		return events ^ ANI_FLASH;
	}

#if BADGE_CLOCK
	if (events & CLOCK_TICK) {
		disp_clock();
		return events ^ CLOCK_TICK;
	}

	if (events & STOPWATCH_TICK) {
		sw_centiseconds++;
		disp_stopwatch();
		return events ^ STOPWATCH_TICK;
	}
#endif

	if (events & BT_REFRESH) {
        if (bt_menu) bt_refresh();
        return events ^ BT_REFRESH;
    }

    if (events & MENU_IDLE) {
		enter_play();
		return events ^ MENU_IDLE;
	}

	if (events & BLE_OFF_DONE) {
		if (badge_cfg.ble_always_on) {
			if (streaming_enabled)
				reload_bmlist(); // refresh the saved pictures behind the live frame
			enter_play();
		} else {
			ble_disable_advertise();
			return_to_menu();
		}
		return events ^ BLE_OFF_DONE;
	}

	return 0;
}

void ble_setup()
{
	if (ble_hardwareInit()) return;
	tmos_clockInit();

	peripheral_init();

	if (! badge_cfg.ble_always_on) {
		ble_disable_advertise();
	}

	devInfo_registerService();
	legacy_registerService();
	batt_registerService();
	ng_registerService();
}

static void spawn_tasks()
{
	common_taskid = TMOS_ProcessEventRegister(common_tasks);

	tmos_start_reload_task(common_taskid, ANI_MARQUE, ANI_MARQUE_SPEED_T / 625);
	tmos_start_reload_task(common_taskid, ANI_FLASH, ANI_FLASH_SPEED_T / 625);
	tmos_start_reload_task(common_taskid, SCAN_BOOTLD_BTN,
				SCAN_BOOTLD_BTN_SPEED_T / 625);
	tmos_start_task(common_taskid, ANI_NEXT_STEP, 500000 / 625);
}

/* Always-on display: nobody may be there to close the menu, so go back to the
 * messages by itself. Every key press redraws the menu and restarts this. */
static void menu_idle_stop()
{
	tmos_stop_task(common_taskid, MENU_IDLE);
}

static void menu_idle_start()
{
	menu_idle_stop();
	if (badge_cfg.ble_always_on)
		tmos_start_task(common_taskid, MENU_IDLE, MENU_IDLE_T / 625);
}

static void clock_stop(void)
{
#if BADGE_CLOCK
    tmos_stop_task(common_taskid, CLOCK_TICK);
    tmos_stop_task(common_taskid, STOPWATCH_TICK);
    sw_state = SW_STOPPED;
#endif
}

static void games_stop(void)
{
#if BADGE_GAMES
	game_stop();
	flappy_stop();
	pong_stop();
#endif
}

static void start_normal_animation()
{
	tmos_start_reload_task(common_taskid, ANI_MARQUE, ANI_MARQUE_SPEED_T / 625);
	tmos_start_reload_task(common_taskid, ANI_FLASH, ANI_FLASH_SPEED_T / 625);
	tmos_start_task(common_taskid, ANI_NEXT_STEP, 500000 / 625);
}

static void stop_all_animation()
{
	tmos_stop_task(common_taskid, ANI_NEXT_STEP);
	tmos_stop_task(common_taskid, ANI_MARQUE);
	tmos_stop_task(common_taskid, ANI_FLASH);
	memset(fb, 0, sizeof(fb));
}

void stream_stop(void)
{
	if (!streaming_enabled)
		return;
	streaming_enabled = false;
	tmos_set_event(common_taskid, STREAM_CHANGED);
}

uint8_t streaming_setting(uint8_t *params, uint16_t len)
{
	if (len != 1 || params[0] > 1)
		return 0xff;
	if (params[0] == 0x00) {
		memset(stream_frame, 0, sizeof(stream_frame));
		streaming_enabled = true;
		tmos_set_event(common_taskid, STREAM_CHANGED);
	} else {
		stream_stop();
	}
	return 0;
}

uint8_t stream_bitmap(uint8_t *params, uint16_t len)
{
	if (!streaming_enabled || !len)
		return 0xff;

	tmos_memcpy(stream_frame, params, min(sizeof(stream_frame), len));
	if (mode == NORMAL)
		tmos_memcpy((void *)fb, stream_frame, sizeof(stream_frame));
	return 0;
}

#ifdef DEBUG
static void debug_init()
{
	GPIOA_SetBits(GPIO_Pin_9);
	GPIOA_ModeCfg(GPIO_Pin_8, GPIO_ModeIN_PU);
	GPIOA_ModeCfg(GPIO_Pin_9, GPIO_ModeOut_PP_5mA);
	UART1_DefInit();
	UART1_BaudRateCfg(921600);
}
#endif

static void disp_bat_stt(int bat_percent, int col, int row)
{
	if (bat_percent < 0) {
		xbm2fb(&batwarn_xbm, fb, col, row);
		return;
	}

	xbm2fb(&bat_xbm, fb, col, row);
	bat_percent /= 10;
	for (int i=1; i <= bat_percent; i++) {
		fb[col + i] = fb[col];
	}
}

#if BADGE_CLOCK || BADGE_SPLASH
static void fb_putchar(char c, int col, int row)
{
	for (int i=0; i < 6; i++) {
		if (col + i >= LED_COLS) break;
		fb[col + i] = (fb[col + i] & ~(0x7f << row))
				| (font5x7[c - ' '][i] << row);
	}
}

static void fb_puts(char *s, int len, int col, int row)
{
	while (*s && len--) {
		fb_putchar(*s, col, row);
		col += 6;
		s++;
	}
}
#endif

static void fb_putchar_small(char c, int col, int row)
{
    for (int i = 0; i < 4; i++) {
        if (col + i >= LED_COLS) break;
        fb[col + i] = (fb[col + i] & ~(0x1f << row)) | (font3x5[c - ' '][i] << row);
    }
}

static void fb_puts_small(char *s, int len, int col, int row)
{
    while (*s && len--) {
        fb_putchar_small(*s, col, row);
        col += 4;
        s++;
    }
}

void security_display(uint32_t key)
{
    char digits[7];
    for (int i = 5; i >= 0; --i) {
        digits[i] = '0' + key % 10;
        key /= 10;
    }
    digits[6] = 0;
    memset(fb, 0, sizeof(fb));
    showing_code = 1;
    fb_puts_small("ENTER CODE", 10, 2, 0);
    fb_puts_small(digits, 6, 10, 6);
}

#if BADGE_CLOCK
// The BLE stack runs on the RTC, setting it drops the connection. So the RTC is
// left alone and the time of day is kept as an offset to it.
static uint32_t clock_offset;

static uint32_t rtc_seconds()
{
    uint16_t year, month, day, hour, minute, second;
    RTC_GetTime(&year, &month, &day, &hour, &minute, &second);
    return hour * 3600UL + minute * 60UL + second;
}

void clock_sync(uint8_t hour, uint8_t minute, uint8_t second)
{
    uint32_t now = (hour * 3600UL + minute * 60UL + second) % 86400;
    clock_offset = (now + 86400 - rtc_seconds()) % 86400;
}
#endif

#ifdef OTA_ENABLED
void disp_ota_progress(uint8_t percent)
{
	if (!ota_display_active) {
		main_menu_visible = false;
		mode = DOWNLOAD;
		stop_all_animation();
		ota_display_active = 1;
	}
	if (percent > 100) percent = 100;

	memset((void *)fb, 0, sizeof(fb));
	fb_puts_small("UPDATING", 8, 6, 0);

	char buf[5];
	int len = 0;
	if (percent >= 100) { buf[len++]='1'; buf[len++]='0'; buf[len++]='0'; }
	else if (percent >= 10) { buf[len++]='0'+(percent/10); buf[len++]='0'+(percent%10); }
	else { buf[len++]='0'+percent; }
	buf[len++] = '%'; buf[len] = '\0';
	fb_puts_small(buf, len, (LED_COLS - len * 4) / 2, 6);
}

void disp_ota_cancel(void)
{
	if (!ota_display_active) return;
	ota_display_active = 0;
	return_to_menu();
}
#endif // OTA_ENABLED

#if BADGE_CLOCK
static void disp_clock(void)
{
    uint32_t t = (rtc_seconds() + clock_offset) % 86400;
    uint16_t hour = t / 3600, minute = t % 3600 / 60;
    memset(fb, 0, sizeof(fb));

    char buf[6];
    buf[0] = '0' + hour / 10;
    buf[1] = '0' + hour % 10;
    buf[2] = ':';
    buf[3] = '0' + minute / 10;
    buf[4] = '0' + minute % 10;
    buf[5] = '\0';

    fb_puts(buf, 5, 2, 2);
}
#endif

static void menu_power_off(void)
{
    mode = POWER_OFF;
    menu_idle_stop();
    stop_all_animation(); // blank the display right away
    // Both keys switch the badge on again, so shutting down while one is
    // held lets its bounce on release do just that. The pin of KEY1 was
    // found by the firmware, do not rely on it being released
    for (int i = 0; isPressed(BOOT_KEY) || (isPressed(LEARNED_KEY) && i < 500); i++)
        DelayMs(10);
    DelayMs(50);
    switch_off();
}

// Keep each label with its action so removing an entry cannot misroute a button.
static const struct {
    const char *label;
    void (*select)(void);
} menu_items[] = {
    { "PLAY", enter_play },
    { "BLUETOOTH", enter_bluetooth_menu },
#if BADGE_CLOCK
    { "CLOCK", enter_clock_submenu },
#endif
#if BADGE_GAMES
    { "GAMES", enter_games_submenu },
#endif
    { "POWER OFF", menu_power_off },
};
enum { MENU_ITEMS_COUNT = sizeof(menu_items) / sizeof(menu_items[0]) };

static void draw_menu(void)
{
    memset(fb, 0, sizeof(fb));

    int page = menu_cursor / 2;
    int item0 = page * 2;
    int item1 = page * 2 + 1;

    // top item
    if (menu_cursor == item0)
        fb_putchar_small('>', 0, 0);
    fb_puts_small((char *)menu_items[item0].label,
                  strlen(menu_items[item0].label), 4, 0);
    if (menu_items[item0].select == enter_play && streaming_enabled)
        fb_puts_small("LIVE", 4, 24, 0);

    // bottom item
    if (item1 < MENU_ITEMS_COUNT) {
        if (menu_cursor == item1)
            fb_putchar_small('>', 0, 6);
        fb_puts_small((char *)menu_items[item1].label,
                      strlen(menu_items[item1].label), 4, 6);
    }
}

static void disp_menu(void)
{
    main_menu_visible = true;
    draw_menu();
    menu_idle_start();
}

static void menu_up(){
	menu_cursor--;
    if (menu_cursor < 0) menu_cursor = MENU_ITEMS_COUNT - 1;
    disp_menu();
}

static void menu_down(){
	menu_cursor++;
	if(menu_cursor > MENU_ITEMS_COUNT - 1) menu_cursor = 0;
	disp_menu();
}

static void menu_select(void)
{
    main_menu_visible = false;
    menu_items[menu_cursor].select();
}

#if BADGE_CLOCK
static void disp_stopwatch(void)
{
    uint32_t cs = sw_centiseconds;
    uint32_t minutes = cs / 6000;
    uint32_t seconds = (cs % 6000) / 100;
    uint32_t centis  = cs % 100;

    char buf[8];
    buf[0] = '0' + minutes % 10;  // M:SS:cs - to be able to fit it on the badge at the usual font size 5x7
    buf[1] = ':';
    buf[2] = '0' + seconds / 10;
    buf[3] = '0' + seconds % 10;
    buf[4] = ':';
    buf[5] = '0' + centis / 10;
    buf[6] = '0' + centis % 10;
    buf[7] = '\0';

    memset(fb, 0, sizeof(fb));
    fb_puts(buf, 7, 2, 2);
}

static void sw_startstop()
{
    if (sw_state == SW_STOPPED) {
        sw_state = SW_RUNNING;
        tmos_start_reload_task(common_taskid, STOPWATCH_TICK, 10000 / 625);
    } else {
        sw_state = SW_STOPPED;
        tmos_stop_task(common_taskid, STOPWATCH_TICK);
    }
}

static void sw_reset()
{
    sw_centiseconds = 0;
    disp_stopwatch();
}

static void sw_back()
{
    sw_state = SW_STOPPED;
    tmos_stop_task(common_taskid, STOPWATCH_TICK);
    enter_clock_submenu();
}

// Clock submenu: 0 = Time, 1 = Stopwatch
static int clock_submenu_sel = 0;

static void disp_clock_submenu()
{
    memset(fb, 0, sizeof(fb));
    if (clock_submenu_sel == 0)
        fb_putchar_small('>', 0, 0);
    else
        fb_putchar_small('>', 0, 6);

    fb_puts_small("TIME", 4, 4, 0);
    fb_puts_small("STOPWATCH", 9, 4, 6);
    menu_idle_start();
}

static void clock_submenu_nav()
{
    clock_submenu_sel ^= 1;
    disp_clock_submenu();
}

static void clock_submenu_select()
{
    menu_idle_stop();
    if (clock_submenu_sel == 0) {
        // Enter Time mode
        tmos_start_reload_task(common_taskid, CLOCK_TICK, 1000000 / 625);
        btn_onOnePress(KEY1, NULL);
        btn_onOnePress(KEY2, NULL);
		btn_onLongPress(KEY1, NULL);
        btn_onLongPress(KEY2, enter_clock_submenu);
    } else {
        // Enter Stopwatch mode
        sw_state = SW_STOPPED;
        sw_centiseconds = 0;
        disp_stopwatch();
        btn_onOnePress(KEY1, sw_startstop);
        btn_onOnePress(KEY2, sw_reset);
		btn_onLongPress(KEY1, NULL);
        btn_onLongPress(KEY2, sw_back);
    }
}
#endif

// The top row is live state. The bottom row is the selected action.
enum { BT_DROP, BT_PAIR, BT_SECURITY, BT_FORGET, BT_BACK, BT_ITEMS };
static const char *bt_actions[] = {
    "DISCONNECT", "PAIR NEW", "SECURITY", "FORGET ALL", "BACK"
};
static int bt_action, bt_confirm;
static uint32_t bt_changed;

static void bt_stop(void)
{
    bt_menu = showing_code = 0;
    tmos_stop_task(common_taskid, BT_REFRESH);
}

static void bt_rows(const char *state, const char *action, int arrow)
{
    memset((void *)fb, 0, sizeof(fb));
    fb_puts_small((char *)state, strlen(state), 0, 0);
    if (arrow) fb_putchar_small('>', 0, 6);
    fb_puts_small((char *)action, strlen(action), arrow ? 4 : 0, 6);
}

static int bt_available(int item)
{
    switch (item) {
    case BT_DROP: return radio_connected();
    case BT_SECURITY: return badge_cfg.ble_security || (!radio_connected() && !radio_error());
    case BT_PAIR: return badge_cfg.ble_security && !radio_connected() && !radio_error();
    case BT_FORGET: return badge_cfg.ble_security && radio_count() > 0;
    default: return 1;
    }
}

static void bt_advance(void)
{
    do { bt_action = (bt_action + 1) % BT_ITEMS; } while (!bt_available(bt_action));
    bt_confirm = 0;
    bt_changed = TMOS_GetSystemClock();
}

static void bt_refresh(void)
{
    char label[12];
    if (mode == DOWNLOAD) {
        if (showing_code || !security_window()) return;
        unsigned seconds = security_seconds();
        strcpy(label, "PAIR IN 00S");
        label[8] += seconds / 10;
        label[9] += seconds % 10;
        bt_rows(radio_connected() ? "CONNECTING" : ble_advertising() ? "SCAN IN APP" : "NOT ON AIR", label, 0);
        return;
    }
    if (mode != MENU) return;
    if (!bt_available(bt_action)) {
        bt_action = BT_ITEMS - 1;
        bt_advance();
    }
    if (bt_confirm) {
        const char *prompt = "FORGET ALL?";
        if (bt_action == BT_SECURITY && (radio_count() == 0 ||
            ((TMOS_GetSystemClock() - bt_changed) / 3200) % 2 == 0))
            prompt = "ALLOW ALL?";
        bt_rows(prompt, "HOLD YES", 1);
        return;
    }
    if (bt_action == BT_SECURITY) {
        bt_rows(badge_cfg.ble_security ? "PAIRED ONLY" : "OPEN TO ALL", bt_actions[bt_action], 1);
        return;
    }
    const char *state = radio_error();
    int link = radio_connected();
    if (!state && ((TMOS_GetSystemClock() - bt_changed) / 3200) % 2)
        state = link ? (radio_trusted() ? "TRUSTED" : "CONNECTED") :
                ble_advertising() ? "ADVERTISING" : "NOT ON AIR";
    if (!state && !badge_cfg.ble_security) state = "OPEN TO ALL";
    if (!state) {
        int count = radio_count();
        if (count < 0) state = "BOND ERROR";
        else if (!count) state = "NOT PAIRED";
        else {
            strcpy(label, "PAIRED 0");
            label[7] += count > 9 ? 9 : count;
            state = label;
        }
    }
    bt_rows(state, bt_actions[bt_action], 1);
}

static void bt_result_back(void) { enter_bluetooth_menu(); }

void security_message(const char *text)
{
    return_to_menu();
    main_menu_visible = false;
    bt_rows(text, "BLUETOOTH", 1);
    btn_onOnePress(KEY1, return_to_menu);
    btn_onOnePress(KEY2, return_to_menu);
    btn_onLongPress(KEY1, bt_result_back);
    btn_onLongPress(KEY2, bt_result_back);
}

static void bt_nav(void)
{
    bt_advance();
    bt_refresh();
    menu_idle_start();
}

static void bt_select(void)
{
    if (!bt_available(bt_action)) { bt_refresh(); return; }
    if (!bt_confirm && (bt_action == BT_FORGET || (bt_action == BT_SECURITY && badge_cfg.ble_security))) {
        bt_confirm = 1;
        bt_changed = TMOS_GetSystemClock();
        bt_refresh();
        menu_idle_start();
        return;
    }
    switch (bt_action) {
    case BT_BACK:
        return_to_menu();
        return;
    case BT_SECURITY:
        if (security_select(badge_cfg.ble_security ? SECURITY_DISABLED : SECURITY_PAIRED))
            security_message("SAVE ERROR");
        else
            enter_bluetooth_menu();
        return;
    case BT_DROP:
        radio_disconnect();
        enter_bluetooth_menu();
        return;
    case BT_FORGET:
        security_message(security_forget() ? "ERASE ERROR" : "FORGOTTEN");
        return;
    case BT_PAIR:
        if (security_enroll()) {
            security_message(radio_connected() ? "CONNECTED" : radio_error() ? radio_error() : "PAIR ERROR");
            return;
        }
        mode = DOWNLOAD;
        menu_idle_stop();
        btn_onOnePress(KEY1, return_to_menu);
        btn_onOnePress(KEY2, return_to_menu);
        btn_onLongPress(KEY1, return_to_menu);
        btn_onLongPress(KEY2, return_to_menu);
#if HW_KEY_COUNT == 4
        auxbtn_onOnePress(KEY3, return_to_menu);
#endif
        bt_refresh();
        return;
    }
}

static void enter_bluetooth_menu(void)
{
    stop_all_animation();
    bt_stop();
    if (!radio_connected()) ble_enable_advertise();
    bt_menu = 1;
    bt_action = BT_ITEMS - 1;
    btn_onOnePress(KEY1, bt_nav);
    btn_onOnePress(KEY2, bt_nav);
#if HW_KEY_COUNT == 4
    auxbtn_onOnePress(KEY3, bt_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    btn_onLongPress(KEY1, bt_select);
    btn_onLongPress(KEY2, bt_select);
#endif
    bt_nav();
    tmos_start_reload_task(common_taskid, BT_REFRESH, 800);
}

#if BADGE_CLOCK
static void enter_clock_submenu(void)
{
    tmos_stop_task(common_taskid, CLOCK_TICK);
    stop_all_animation();
    clock_submenu_sel = 0;

    btn_onOnePress(KEY1, clock_submenu_nav);
    btn_onOnePress(KEY2, clock_submenu_nav);
#if HW_KEY_COUNT == 4
	btn_onLongPress(KEY1, NULL);
    btn_onLongPress(KEY2, NULL);
    auxbtn_onOnePress(KEY3, clock_submenu_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    btn_onLongPress(KEY1, clock_submenu_select);
    btn_onLongPress(KEY2, badge_cfg.ble_always_on ? clock_submenu_select : return_to_menu);
#endif

    disp_clock_submenu();
}
#endif

#if BADGE_GAMES
// Games submenu: 0 = Snake, 1 = Flappy, 2 = Pong
#define GAMES_COUNT 3
static int games_submenu_sel = 0;

static void disp_games_submenu(void)
{
    memset(fb, 0, sizeof(fb));
    static const char *labels[] = { "SNAKE", "FLAPPY", "PONG" };

    int page  = games_submenu_sel / 2;
    int item0 = page * 2;
    int item1 = page * 2 + 1;

    if (games_submenu_sel == item0)
        fb_putchar_small('>', 0, 0);
    fb_puts_small((char *)labels[item0], strlen(labels[item0]), 4, 0);

    if (item1 < GAMES_COUNT) {
        if (games_submenu_sel == item1)
            fb_putchar_small('>', 0, 6);
        fb_puts_small((char *)labels[item1], strlen(labels[item1]), 4, 6);
    }
    menu_idle_start();
}

static void games_submenu_nav(void)
{
    games_submenu_sel = (games_submenu_sel + 1) % GAMES_COUNT;
    disp_games_submenu();
}

static void games_submenu_select(void)
{
    mode = GAME;
    menu_idle_stop();
    stop_all_animation();
#if HW_KEY_COUNT != 4
    btn_onLongPress(KEY1, NULL);
    btn_onLongPress(KEY2, return_to_menu);
#endif
    switch (games_submenu_sel) {
        case 0:
            game_start((uint16_t *)fb);
            break;
        case 1:
            flappy_start((uint16_t *)fb);
            break;
        case 2:
            pong_start((uint16_t *)fb);
            break;
    }
}

static void enter_games_submenu(void)
{
    games_submenu_sel = 0;
    stop_all_animation();

    btn_onOnePress(KEY1, games_submenu_nav);
    btn_onOnePress(KEY2, games_submenu_nav);
#if HW_KEY_COUNT == 4
    auxbtn_onOnePress(KEY3, games_submenu_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    btn_onLongPress(KEY1, games_submenu_select);
    btn_onLongPress(KEY2, badge_cfg.ble_always_on ? games_submenu_select : return_to_menu);
#endif

    disp_games_submenu();
}
#endif

void return_to_menu()
{
    bt_stop();
    if (security_window()) {
        security_close();
        radio_disconnect();
    }
    games_stop();
    stop_all_animation();
    clock_stop();

    mode = MENU;
    btn_onOnePress(KEY1, menu_up);
    btn_onOnePress(KEY2, menu_down);
#if HW_KEY_COUNT == 4
    btn_onLongPress(KEY1, NULL);
    btn_onLongPress(KEY2, NULL);
    auxbtn_onOnePress(KEY3, menu_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    // Holding either key opens the entry, a short press moves the cursor
    btn_onLongPress(KEY1, menu_select);
    btn_onLongPress(KEY2, menu_select);
#endif
    disp_menu();
}

static void disp_charging()
{
#ifdef OTA_ENABLED
	uint32_t elapsed_ms = 0;
#endif
	int blink = 0;
	while (1) {
		if (!badge_cfg.ble_always_on)
			btn_tick();
		int percent = batt_raw2percent(batt_raw());

#ifdef OTA_ENABLED
		if (!ota_confirmed && elapsed_ms >= OTA_BOOT_CONFIRM_TIMEOUT_MS) {
			ota_confirm_boot();
			ota_confirmed = 1;
		}
#endif

		// always-on: show the level once and start, even on the charger
		if (charging_status() && !badge_cfg.ble_always_on) {
			disp_bat_stt(blink ? percent : 0, 2, 2);
#if BADGE_SPLASH
			if (ani_xbm_next_frame(&fabm_xbm, fb, 16, 0) == 0) {
				fb_puts(VERSION_ABBR, sizeof(VERSION_ABBR), 16, 2);
				fb_putchar(' ', 40, 2);
			}
#endif
#ifdef OTA_ENABLED
			elapsed_ms += 500;
#endif
			blink = !blink;
			DelayMs(500);
		} else {
			disp_bat_stt(percent, 7, 2);
			DelayMs(500);
			return;
		}
	}
}

void clean_bmlist()
{
	bm_t *curr_bm = bmlist_current();
	while (curr_bm->next != curr_bm)
		bmlist_drop(curr_bm->next);
}

static void reload_bmlist(void)
{
	clean_bmlist();
	load_bmlist();
}

static void enter_play(void)
{
	main_menu_visible = false;
	mode = NORMAL;
	bt_stop();
	menu_idle_stop();
	menu_cursor = 0; // Play
	games_stop();
	clock_stop();
	btn_onLongPress(KEY2, return_to_menu);
#if HW_KEY_COUNT == 4
	auxbtn_onOnePress(KEY3, return_to_menu);
	auxbtn_onOnePress(KEY4, return_to_menu);
#endif
	if (streaming_enabled) {
		stop_all_animation();
		btn_onOnePress(KEY1, return_to_menu);
		btn_onOnePress(KEY2, return_to_menu);
		btn_onLongPress(KEY1, return_to_menu);
		tmos_memcpy((void *)fb, stream_frame, sizeof(stream_frame));
		return;
	}
	btn_onOnePress(KEY1, NULL);
	btn_onOnePress(KEY2, bm_transition);
	btn_onLongPress(KEY1, NULL);
	reload_bmlist();
	start_normal_animation();
}

static void key1_found(uint8_t pin, uint8_t high)
{
	badge_cfg.key1_pin = pin;
	badge_cfg.key1_high = high;
	cfg_writeflash_def(&badge_cfg);

	// The first press on a new board learns the pin instead of sending a tap.
	if (streaming_enabled) {
		if (mode == NORMAL)
			return_to_menu();
		return;
	}
	main_menu_visible = false;
	stop_all_animation();
	fb_puts_small("KEY1 OK", 7, 8, 3);
	if (badge_cfg.ble_always_on)
		tmos_start_task(common_taskid, MENU_IDLE, 2000000 / 625);
}

static void disp_ble_off()
{
    main_menu_visible = false;
    memset(fb, 0, sizeof(fb));
    fb_puts_small("BLUETOOTH", 9, 4, 0);
    fb_puts_small("OFF", 3, 4, 6);
}

#define SWITCH_ON_HOLD (800)  // ms that a key has to be held
#define SWITCH_ON_WAIT (2000) // ms without any key until the badge goes off again

/* The badge was off and something woke it up: a key that was only touched, a
 * disturbance, or a reset. Nobody notices that, because it only starts when a key is
 * held. KEY2 does not wake it up before it is released, so that one has to be pressed
 * once more. */
static void wait_for_switch_on()
{
    DelayMs(5); // the pull-ups were switched on just now
    uint8_t keys = (isPressed(KEY1) ? OFFLOG_KEY1 : 0) | (isPressed(KEY2) ? OFFLOG_KEY2 : 0);

    for (int idle = 0; idle < SWITCH_ON_WAIT; idle += 10) {
        // As long as KEY1 is not known holding it does nothing, so then it just starts
        if (!btn_key1_known() || btn_held(KEY1) >= SWITCH_ON_HOLD
                || btn_held(KEY2) >= SWITCH_ON_HOLD) {
            offlog_add(OFFLOG_ON, keys);
            btn_ignore();
            return;
        }
        DelayMs(10);
        if (isPressed(KEY1) || isPressed(KEY2))
            idle = 0;
    }
    offlog_add(OFFLOG_WOKEN, keys);
    poweroff(true);
}

void handle_after_rx()
{
    if (common_taskid == INVALID_TASK_ID)
        return; // still booting, the message is loaded from flash anyway
    bt_stop();
    is_play_sequentially = 1; // show all parts of the new message
    if (badge_cfg.reset_rx) {
        SYS_ResetExecute();
    } else {
        clock_stop();
        stop_all_animation();
        if (badge_cfg.ble_always_on) {
            // stay reachable and show what was received
            tmos_set_event(common_taskid, BLE_OFF_DONE);
        } else {
            disp_ble_off();
            tmos_start_task(common_taskid, BLE_OFF_DONE, 1500000 / 625);
        }
    }
}

int main()
{
#ifdef OTA_ENABLED
	ReadImageFlag();
#endif
	SetSysClock(CLK_SOURCE_PLL_60MHz);

#ifdef DEBUG
	debug_init(); // takes PA8 and PA9
#endif
	PRINT("\nDebug console is on UART%d\n", DEBUG);

	cfg_init(); // disp_charging() needs ble_always_on
	btn_key1_set(badge_cfg.key1_pin, badge_cfg.key1_high);
	badge_timer_priorities();
	btn_init();
	if (offlog_is_off())
		wait_for_switch_on();

	cdc_onWrite(legacy_usb_rx);
	hiddev_onWrite(legacy_usb_rx);
	usb_start();

	led_init();
	TMR0_TimerInit((FREQ_SYS / 2000) / 2);
	TMR0_ITCfg(ENABLE, TMR0_3_IT_CYC_END);
	PFIC_EnableIRQ(TMR0_IRQn);

	bmlist_init(LED_COLS * 4);

	btn_onOnePress(KEY1, menu_up);
	btn_onOnePress(KEY2, menu_down);
	btn_onLongPress(KEY1, menu_select);

#if HW_KEY_COUNT == 4
	auxbtn_init();
	auxbtn_onOnePress(KEY3, menu_select);
	auxbtn_onOnePress(KEY4, return_to_menu);
#endif

	power_init();
	btn_onKey1Found(key1_found);
	disp_charging();
#ifdef OTA_ENABLED
	if (!ota_confirmed) {
		ota_confirm_boot();
		ota_confirmed = 1;
	}
#endif
#if BADGE_SPLASH
	xbm_t spl = {
		.bits = badge_cfg.splash_bm_bits,
		.w = badge_cfg.splash_bm_w,
		.h = badge_cfg.splash_bm_h,
		.fh = badge_cfg.splash_bm_fh,
	};
	while (ani_xbm_scrollup_pad(&spl, 11, 11, 11, (uint16_t *)fb, 0, 0) != 0)
		DelayMs(badge_cfg.splash_speedT);
#endif

	if (!badge_cfg.ble_always_on)
		load_bmlist(); // otherwise enter_play() does it below

	ble_setup();

	spawn_tasks();
	btn_init_task();
	btn_ignore(); // whatever was pressed while the badge started
#if HW_KEY_COUNT == 4
	auxbtn_init_task();
#endif

#if BADGE_GAMES
	game_init();
	flappy_init();
	pong_init();
#endif
	stop_all_animation();

	if (badge_cfg.ble_always_on) {
		enter_play();
	} else {
		mode = MENU;
		disp_menu();
	}
	while (1) {
		TMOS_SystemProcess();
        security_poll();
		watchdog_feed();
	}
}

__INTERRUPT
__HIGH_CODE
void TMR0_IRQHandler(void)
{
	static unsigned tick, off_phase;
	if (!TMR0_GetITFlag(TMR0_3_IT_CYC_END))
		return;

	// A radio interrupt may take us past another tick. Acknowledge this
	// one first so we don't clear the next tick when we resume.
	TMR0_ClearITFlag(TMR0_3_IT_CYC_END);
	unsigned phase = tick % BRIGHTNESS_LEVELS;
	if (phase == 0) {
		unsigned pair = tick / BRIGHTNESS_LEVELS;
		// Latch the duty for this pair. At full brightness there is no
		// off phase. Otherwise release once and leave the pins floating.
		off_phase = 1 + (badge_cfg.led_brightness & (BRIGHTNESS_LEVELS - 1));
		led_write2dcol(pair, fb[2 * pair], fb[2 * pair + 1]);
	} else if (phase == off_phase) {
		leds_releaseall();
	}

	if (++tick == LED_COLS / 2 * BRIGHTNESS_LEVELS)
		tick = 0;
}
