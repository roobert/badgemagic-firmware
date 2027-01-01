#include "ISP583.h"
#include <stdio.h>
#include <string.h>

#include "sim.h"
#include "font3x5.h"
#include "interrupts.h"
#include "security.h"
#include "ble/bonds.h"
#include "util/crc.h"
#include <stddef.h>

/* Entries of the menu */
enum {
	ENTRY_ANIMATION, ENTRY_BLUETOOTH,
#if BADGE_CLOCK
	ENTRY_CLOCK,
#endif
#if BADGE_GAMES
	ENTRY_GAMES,
#endif
	ENTRY_OFF
};

/* Boots with picture 1 on the display */
static void start_with_message(void)
{
	start();
	check(send(still(1)) == 0, "message accepted");
	run(1000);
	check(mode == NORMAL && shows(1), "message is on the display");
}

static void select_off(void)
{
	press(&key2, HOLD);
	for (int i = 0; i < ENTRY_OFF; i++)
		press(&key2, TAP);
}

// All pixels lit drives one source and all 22 sinks. Each of the 22
// column pairs needs a different source. Off phases float the entire matrix.
static void display_timer(void)
{
	start();
	check(radio_can_preempt_timers(), "both radio IRQs have priority over both GPIO timers");
	check(PFIC->IPRIOR[BLEB_IRQn] == 0 && PFIC->IPRIOR[BLEL_IRQn] == 0,
	      "firmware leaves the radio's own priorities alone");

	const uint32_t other[] = { GPIO_Pin_1 | GPIO_Pin_13, GPIO_Pin_16 | GPIO_Pin_22 };
	for (int b = 0; b < 2; ++b) {
		sim_gpio[b][GPIO_DIR / 4] = other[b];
		sim_gpio[b][GPIO_OUT / 4] = other[b];
		sim_gpio[b][GPIO_PD_DRV / 4] = other[b];
	}
	for (int i = 0; i < LED_COLS; ++i)
		fb[i] = (1u << LED_ROWS) - 1;

	for (int level = 0; level < BRIGHTNESS_LEVELS; ++level) {
		badge_cfg.led_brightness = level;
		uint32_t sources[2] = {0};
		for (int pair = 0; pair < LED_COLS / 2; ++pair) {
			for (int phase = 0; phase < BRIGHTNESS_LEVELS; ++phase) {
				TMR0_IRQHandler();
				int driven = 0, high = 0;
				for (int b = 0; b < 2; ++b) {
					uint32_t dir = sim_gpio[b][GPIO_DIR / 4];
					uint32_t out = sim_gpio[b][GPIO_OUT / 4];
					uint32_t drv = sim_gpio[b][GPIO_PD_DRV / 4];
					check((dir & out & drv & other[b]) == other[b], "non-LED pins unchanged");
					check(drv == dir, "strong drive only while the dense pattern is lit");
					dir &= ~other[b];
					driven += __builtin_popcount(dir);
					high += __builtin_popcount(dir & out);
					if (phase == 0) sources[b] |= dir & out;
				}
				check(driven == (phase <= level ? 23 : 0), "correct brightness duty");
				check(high == (phase <= level ? 1 : 0), "one source at a time");
			}
		}
		check(__builtin_popcount(sources[0]) + __builtin_popcount(sources[1]) == LED_COLS / 2,
		      "all column pairs refreshed once per frame");
	}
	// Decreasing brightness after the first tick must not skip the off edge.
	badge_cfg.led_brightness = 2;
	TMR0_IRQHandler();
	TMR0_IRQHandler();
	badge_cfg.led_brightness = 0;
	TMR0_IRQHandler();
	TMR0_IRQHandler();
	for (int b = 0; b < 2; ++b)
		check(sim_gpio[b][GPIO_DIR / 4] == other[b], "latched duty finishes the current pair");
}

/* Menu ----------------------------------------------------------------------------- */

static void menu(void)
{
	start_with_message();
	press(&key2, TAP);
	press(&key1, TAP);
	run(500);
	check(mode == NORMAL && shows(1), "short presses change nothing");

	press(&key2, HOLD);
	check(mode == MENU, "holding KEY2 opens the menu");
	run(8500);
	check(mode == MENU, "it is still there after 9 s");
	run(3000);
	check(mode == NORMAL && shows(1), "after 10 s the message is back by itself");

	open_entry(ENTRY_ANIMATION);
	run(1000);
	check(mode == NORMAL && shows(1), "holding KEY2 opens an entry");
	press(&key2, HOLD);
	press(&key1, HOLD);
	run(1000);
	check(mode == NORMAL && shows(1), "holding KEY1 does so too");

	press(&key2, HOLD);
	run(8000);
	press(&key2, TAP);
	run(8000);
	check(mode == MENU, "a key press starts the 10 s again");
	run(3000);
	check(mode == NORMAL, "and then the menu closes");
}

static void pairing(void)
{
	start_with_message();
	open_entry(ENTRY_BLUETOOTH);
	check(mode == MENU, "Bluetooth status opens");
	run(1500);
	press(&key1, TAP);
	check(seen.advertising, "Bluetooth is on");
	run(12000);
	check(mode == NORMAL && shows(1), "after 10 s the message is back");
	check(seen.advertising, "Bluetooth stays on");

	open_entry(ENTRY_BLUETOOTH);
	check(send(still(2)) == 0, "a message is accepted in the Bluetooth menu");
	run(1000);
	check(shows(2), "and displayed");
}

#if BADGE_CLOCK
static void clock_mode(void)
{
	struct message *m = still(1);

	start();
	m->data[41] = 23; // time of day in the message
	m->data[42] = 59;
	m->data[43] = 30;
	send(m);
	run(1000);
	check(seen.rtc_set == 0, "the clock of the Bluetooth stack is left alone");
	open_entry(ENTRY_CLOCK);
	press(&key2, HOLD);
	run(1500);
	check(shows_text("23:59", 2, 2), "the clock shows the time of the message");
	run(30000);
	check(shows_text("00:00", 2, 2), "it goes on and stays until it is closed");
	press(&key2, HOLD);
	run(11000);
	check(mode == NORMAL && shows(1), "the message is back");
}
#endif

#if BADGE_GAMES
static void games(void)
{
	bool steady = true;

	start_with_message();
	open_entry(ENTRY_GAMES);
	press(&key2, HOLD);
	run(900);
	check(mode == GAME, "Snake runs");
	send(still(2));
	run(1000);
	for (int i = 0; i < 40; i++) {
		run(500);
		steady &= mode == NORMAL && shows(2);
	}
	check(steady, "a message ends the game and stays on the display");

	for (int game = 0; game < 3; game++) {
		open_entry(ENTRY_GAMES);
		for (int i = 0; i < game; i++)
			press(&key2, TAP);
		press(&key2, HOLD);
		check(mode == GAME, "game runs");
		run(90000);
		check(mode == NORMAL && shows(2), "the message is back when the game is over");
	}
}
#endif

static int line_is(const char *text, int row)
{
    for (unsigned x = 0; x < 44; ++x) {
        unsigned expected = x / 4 < strlen(text) ? font3x5[text[x / 4] - ' '][x % 4] : 0;
        if (((fb[x] >> row) & 31u) != expected) return 0;
    }
    return 1;
}

static void menu_options(void)
{
	start_with_message();
	press(&key2, HOLD);
	check(line_is(">PLAY", 0) && line_is(" BLUETOOTH", 6), "Play and Bluetooth first");
	press(&key2, TAP);
	check(line_is(">BLUETOOTH", 6), "Bluetooth selected");
#if BADGE_CLOCK
	press(&key2, TAP);
	check(line_is(">CLOCK", 0), "clock and stopwatch enabled");
#endif
#if BADGE_GAMES
	press(&key2, TAP);
	check(line_is(">GAMES", (ENTRY_GAMES % 2) * 6), "games enabled");
#endif
	press(&key2, TAP);
	check(line_is(">POWER OFF", (ENTRY_OFF % 2) * 6), "power off follows the enabled entries");
	if (ENTRY_OFF % 2 == 0)
		check(line_is("", 6), "unused row is blank");
	press(&key2, TAP);
	check(line_is(">PLAY", 0), "wrap to Play");
	press(&key1, TAP);
	check(line_is(">POWER OFF", (ENTRY_OFF % 2) * 6), "wrap back to Power Off");
}

static void pairing_setup(void)
{
    start();
    check(security_authorized() && !badge_cfg.ble_security, "open on blank flash");
    check(security_enroll() != 0, "cannot enroll while open");
    open_entry(ENTRY_BLUETOOTH);
    check(line_is("OPEN TO ALL", 0) && line_is(">SECURITY", 6), "open access toggle");
    run(2500);
    check(line_is("OPEN TO ALL", 0), "access stays visible");
    press(&key2, HOLD);
    check(line_is("NOT PAIRED", 0) && line_is(">PAIR NEW", 6), "ready to pair");
    press(&key2, TAP);
    check(line_is("PAIRED ONLY", 0) && line_is(">SECURITY", 6), "restricted access toggle");
    press(&key2, HOLD);
    check(line_is("ALLOW ALL?", 0) && badge_cfg.ble_security, "opening access needs confirmation");
    press(&key2, TAP);
    check(line_is(">BACK", 6) && badge_cfg.ble_security, "tap cancels without changing access");
    press(&key2, TAP);
    press(&key2, TAP);
    press(&key2, HOLD);
    press(&key2, HOLD);
    check(line_is("OPEN TO ALL", 0) && security_authorized(), "confirm switches back to open");
    press(&key2, HOLD);
    check(badge_cfg.ble_security == SECURITY_PAIRED, "toggle protects again");
    check(send(still(1)) != 0, "untrusted upload rejected");
    uint8_t packet[16] = "1234";
    check(legacy_ble_rx(packet, 16) != 0, "legacy credential rejected");
    run(12000);
    open_entry(ENTRY_BLUETOOTH);
    press(&key2, HOLD);
    check(security_window(), "pairing window open");
    check(line_is("SCAN IN APP", 0) && line_is("PAIR IN 60S", 6), "pairing instructions");
    run(1000);
    check(line_is("PAIR IN 59S", 6), "live countdown");
    run(60000);
    check(!security_window() && mode != DOWNLOAD, "pairing timeout");
    extern uint8_t simulated_pair_mode;
    check(simulated_pair_mode == GAPBOND_PAIRING_MODE_NO_PAIRING, "expiry disables pairing requests");
}

static void pairing_restart(void)
{
    extern uint8_t simulated_flags, simulated_pair_mode;
    extern uint32_t simulated_key;
    extern unsigned simulated_erases;
    start();
    check(badge_cfg.ble_security == SECURITY_PAIRED && !security_window(), "protected after reboot");
    check(command("01 02") != 0 && !seen.restart && command("06") != 0, "untrusted settings rejected");
    check(command("02 00") != 0 && command("04 01 41") != 0, "untrusted control rejected");
    bonds_connected(1);
    bond_managers.passcodeCB(NULL, 1, 0, 1);
    check(!simulated_key && !security_authorized(), "no remote enrollment");
    bonds_disconnected(0x13);
    check(simulated_pair_mode == GAPBOND_PAIRING_MODE_NO_PAIRING, "no pairing on boot");
    check(!security_enroll(), "start enrollment for early link loss");
    bonds_connected(1);
    bonds_disconnected(0x08);
    check(!security_window() && line_is("DROP 08", 0), "early disconnect stops countdown");
    check(!security_enroll(), "open window for link loss");
    check(simulated_pair_mode == GAPBOND_PAIRING_MODE_INITIATE, "request security on local enrollment");
    bonds_connected(1);
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_STARTED, SUCCESS);
    bond_managers.passcodeCB(NULL, 1, 0, 1);
    bonds_disconnected(0x08);
    check(!security_window() && line_is("LINK 08", 0), "link error replaces stale passkey");
    check(!security_enroll(), "allow local enrollment");
    bonds_connected(1);
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_STARTED, SUCCESS);
    simulated_flags = LINK_BOUND | LINK_ENCRYPTED | LINK_AUTHENTICATED;
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_COMPLETE, SUCCESS);
    check(!security_authorized() && !security_window(), "reject pairing without secure connections");
    check(line_is("SC REQUIRED", 0), "local rejection is distinct from protocol errors");
    bonds_disconnected(0x13);
    check(!security_enroll(), "retry after rejection");
    bonds_connected(1);
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_STARTED, SUCCESS);
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_COMPLETE, 0x0B);
    check(line_is("PAIR 0B", 0), "preserve stack failure even when SC did not complete");
    bonds_disconnected(0x13);
    simulated_flags = 0;
    check(!security_enroll() && simulated_pair_mode == GAPBOND_PAIRING_MODE_INITIATE, "open enrollment");
    bonds_connected(1);
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_STARTED, SUCCESS);
    bond_managers.passcodeCB(NULL, 1, 0, 1);
    check(simulated_key && simulated_key <= 999999, "display passkey");
    extern gapEccCBs_t *simulated_ecc;
    uint8_t pub[64], priv[32], peer[64], other[32], a[32], b[32], tag[16];
    check(simulated_ecc && !simulated_ecc->gen_key_pair(pub,priv) &&
          !simulated_ecc->gen_key_pair(peer,other) && memcmp(pub,peer,64), "independent keys");
    check(!simulated_ecc->gen_dhkey(pub,pub+32,other,a) &&
          !simulated_ecc->gen_dhkey(peer,peer+32,priv,b) && !memcmp(a,b,32), "shared secret agrees");
    check(!simulated_ecc->alg_f6(a,a,b,priv,pub,0,pub,0,peer,tag), "SC check dispatched");
    simulated_flags = LINK_ENCRYPTED | LINK_AUTHENTICATED;
    check(!security_authorized(), "no access until bonded");
    bond_managers.pairStateCB(1, GAPBOND_PAIRING_STATE_BOND_SAVED, SUCCESS);
    check(security_authorized() && !security_window() &&
          simulated_pair_mode == GAPBOND_PAIRING_MODE_NO_PAIRING, "saved bond closes enrollment");
    bonds_disconnected(0x13);
    check(!security_authorized(), "disconnect drops access");
    bonds_connected(2);
    simulated_flags = LINK_BOUND | LINK_ENCRYPTED;
    check(!security_authorized(), "unauthenticated link rejected");
    simulated_flags = LINK_BOUND | LINK_AUTHENTICATED;
    check(!security_authorized(), "unencrypted link rejected");
    simulated_flags |= LINK_ENCRYPTED;
    check(security_authorized(), "trusted reconnection");
    check(command("02 00") == 0 && command("02 01") == 0, "trusted streaming");
    check(send(still(1)) == 0, "trusted upload");
    // 139 chunks plus a 64-byte header occupy 100 padded BLE writes.
    static struct message upload;
    uint16_t columns[139 * 8];
    for (unsigned i = 0; i < 139 * 8; ++i) columns[i] = i & 0x7ff;
    message_start(&upload);
    message_add(&upload, LEFT, columns, 139 * 8);
    check((upload.len + 15) / 16 == 100, "100 packet fixture");
    for (int i = 0; i < 100; ++i) {
        check(!legacy_ble_rx(upload.data + 16 * i, 16), "protected packet accepted");
        run(30);
    }
    uint8_t saved[1600];
    check(!flash_read(0, saved, upload.len) && !memcmp(saved, upload.data, upload.len),
          "protected upload saved past packet 63 and 1 KiB");
    check(!security_forget() && simulated_erases && !security_authorized(), "forget revokes link");
    check(badge_cfg.ble_security == SECURITY_PAIRED, "forget stays protected");
    bonds_disconnected(0x13);
    check(!security_select(SECURITY_DISABLED) && security_authorized(), "physical recovery");
}

static void provider_setup(void)
{
    extern uint8_t test_seed[32];
    extern gapEccCBs_t *simulated_ecc;
    start();
    check(!radio_error() && simulated_ecc, "registered before enabling SC");
    uint8_t pub[64], priv[32], next[64];
    check(!simulated_ecc->gen_key_pair(pub,priv), "key generated");
    bonds_init();
    check(!simulated_ecc->gen_key_pair(next,priv) && memcmp(pub,next,64), "fresh boot keys");
    simulated_ecc = NULL;
    uint8_t enable = TRUE;
    check(GAPBondMgr_SetParameter(GAPBOND_PERI_SC_PROTECTION,1,&enable) == bleNoResources,
          "SDK refuses missing provider");
    test_seed[0] = 0;
    bonds_init();
    check(radio_error() && security_select(SECURITY_PAIRED) && !simulated_ecc, "no seed fails closed");
}

static void storage_bounds(void)
{
    start();
    bleConfig_t cfg = {0};
    bonds_storage(&cfg);
    uint32_t page[64] = {123}, readback[64];
    uint32_t end = cfg.SNVAddr + cfg.SNVBlock * cfg.SNVNum;
    check(end <= 0x7000 && cfg.SNVAddr >= 0x1000, "isolated storage");
    check(!cfg.writeFlashCB(cfg.SNVAddr, 64, page), "store bond page");
    check(cfg.writeFlashCB(end, 64, page) && cfg.writeFlashCB(0, 64, page) &&
          cfg.writeFlashCB(end-256, 65, page) && cfg.readFlashCB(0, UINT32_MAX, page), "reject overflow");
    check(!send(still(1)), "animation saved");
    check(!cfg.readFlashCB(cfg.SNVAddr, 64, readback) && !memcmp(page, readback, sizeof(page)),
          "animation preserved bonds");
}

static void migrate_security(void)
{
    start();
    badge_cfg.ble_security = SECURITY_PAIRED;
    memcpy(badge_cfg.ble_devname, "Test", 5);
    size_t prefix = offsetof(badge_cfg_t, ble_always_on);
    uint8_t *old = (uint8_t *)&badge_cfg + prefix;
    size_t len = sizeof(badge_cfg) - prefix;
    old[len - 1] = crc_cal(old, len - 1);
    memset(flash + FLASH_SIZE - 512, 0xff, 512);
    memcpy(flash + FLASH_SIZE - len - 1, old, len);
    cfg_init();
    check(badge_cfg.ble_security == SECURITY_PAIRED && !strcmp(badge_cfg.ble_devname,"Test"),
          "existing protected config migrates to paired");
    badge_cfg.version = 0xB501;
    badge_cfg.reserved = 1234;
    badge_cfg.ble_security = 2;
    check(!cfg_writeflash_def(&badge_cfg), "old static record");
    cfg_init();
    check(badge_cfg.version == CFG_VERSION && badge_cfg.reserved == UINT16_MAX &&
          badge_cfg.ble_security == SECURITY_PAIRED, "discard static code and protect access");
    flash[FLASH_SIZE-2] ^= 1;
    cfg_init();
    check(!security_authorized(), "corrupt configuration fails closed");
}

/* Power ---------------------------------------------------------------------------- */

static void off_with(volatile bool *key)
{
	start_with_message();
	select_off();
	*key = true;
	run(1500);
	check(!seen.power_off, "the badge waits until the key is released");
	check(pixels() == 0, "the display is dark right away");
	*key = false;
	run(500);
	check(seen.power_off && !seen.off_with_key, "then it is off");
}

static void off_with_key1(void)
{
	off_with(&key1);
}

static void off_with_key2(void)
{
	off_with(&key2);
}

/* Off and on. Every part is a new start of the badge, with whatever woke it up. */

static void goes_off(void)
{
	start_with_message();
	select_off();
	press(&key2, HOLD);
	check(seen.power_off && seen.rtc_set == 1, "the badge goes off, the time starts at 0");
}

static void stays_off(void)
{
	bool dark = !seen.usb;

	for (int i = 0; i < 1000; i++) {
		run(10);
		dark &= pixels() == 0 && !seen.usb;
	}
	check(dark, "nothing of this is to be seen");
	check(seen.power_off == 1 && seen.rtc_set == 0, "the badge is off again, the time goes on");
}

static void comes_on(void)
{
	check(pixels() > 0 && seen.usb, "the badge starts");
	run(5000);
	check(mode == NORMAL && shows(1), "the message is there, no menu");
	check(!seen.bootloader && !seen.power_off, "and it keeps running");
}

static void disturbed(void) // a disturbance or a reset, or KEY2 was released
{
	stays_off();
}

static void key1_touched(void)
{
	key1 = true;
	run(700);
	key1 = false;
	stays_off();
}

static void key1_flutters(void)
{
	for (int i = 0; i < 200; i++) {
		key1 = i & 1;
		run(rand() % 60);
	}
	key1 = false;
	stays_off();
}

static void both_touched(void)
{
	for (int i = 0; i < 4; i++) {
		run(1500);
		check(!seen.power_off, "the badge waits for a key");
		press(i & 1 ? &key1 : &key2, 500);
	}
	stays_off();
}

static void key1_held(void)
{
	key1 = true;
	run(1000);
	key1 = false;
	comes_on();
}

static void key1_held_very_long(void)
{
	key1 = true;
	run(8000);
	check(mode == NORMAL && shows(1), "the message is there although KEY1 is still down");
	key1 = false;
	run(1000);
	check(mode == NORMAL && shows(1), "releasing it changes nothing");
	press(&key2, HOLD);
	press(&key1, TAP);
	press(&key1, HOLD);
	check(seen.power_off && seen.rtc_set == 1, "KEY1 works as usual afterwards");
}

static void key2_twice(void)
{
	run(1000); // woke up when it was released
	key2 = true;
	run(1000);
	key2 = false;
	comes_on();
}

static void just_starts(void)
{
	run(5000);
	check(mode == NORMAL && shows(1), "it starts without any key");
}

static void off_and_on(void)
{
	next_start(goes_off);
	next_start(disturbed);
	next_start(key1_touched);
	next_start(key1_flutters);
	next_start(both_touched);
	next_start(key1_held);
	next_start(just_starts); // a reset while the badge is on
	next_start(goes_off);
	next_start(key2_twice);
	next_start(just_starts);
	next_start(goes_off);
	next_start(key1_held_very_long);
	next_start(disturbed);
	next_start(key1_held);
}

/* Without Bluetooth always on the badge starts with the menu, and keys already count
 * while it shows the charging level */
static void goes_off_from_menu(void)
{
	start_with_message();
	check(command("04 00 00") == 0 && command("06") == 0, "Bluetooth is not always on");
	switch_off();
	run(100);
	check(seen.power_off, "the badge goes off");
}

static void comes_on_with_menu(void)
{
	board.charging = turn == 1;
	key1 = true;
	run(3000);
	board.charging = false;
	run(3000);
	key1 = false;
	run(1000);
	check(mode == MENU && pixels() > 0, "it starts with the menu, KEY1 has not opened anything");
}

static void on_with_menu(void)
{
	next_start(goes_off_from_menu);
	next_start(disturbed);
	next_start(comes_on_with_menu);
}

static void log_is_right(void)
{
	static const uint8_t what[] = { 0xA1, 0xA2, 0xA2, 0xA3 }, keys[] = { 0, 0, 1, 1 };
	char hex[16];

	board.off_seconds = 100000;
	key1_held();
	for (int i = 0; i < 4; i++) {
		sprintf(hex, "08 04 %02x", i);
		check(command(hex) == 0 && seen.data_len == 8, "the badge tells an entry of the log");
		check(seen.data[0] == what[i] && seen.data[2] == keys[i], "with what happened");
		check(seen.data[1] == 5, "and the kind of reset");
		check(*(uint32_t *)&seen.data[4] == (i == 0 ? 0 : 100000), "and the time");
	}
	check(command("08 04 04") == 0xFF && !seen.data_len, "there are no more entries");
	check(command("08 04 ff") == 0xFF && command("08 04") == 0xFE, "nonsense is rejected");
}

static void disturbed_after_a_day(void)
{
	board.off_seconds = 99998;
	disturbed();
}

static void key1_touched_after_a_day(void)
{
	board.off_seconds = 99999;
	key1_touched();
}

static void off_log(void)
{
	next_start(goes_off);
	next_start(disturbed_after_a_day);
	next_start(key1_touched_after_a_day);
	next_start(log_is_right);
}

/* More wake-ups than there is space for */
static void off_log_full(void)
{
	next_start(goes_off);
	for (int i = 0; i < 40; i++)
		next_start(disturbed);
	next_start(key1_held);
	next_start(just_starts);
	next_start(goes_off);
	next_start(disturbed);
	next_start(key1_held);
}

static void goes_off_by_command(void)
{
	start_with_message();
	command("01 00");
	run(100);
	check(seen.power_off && seen.rtc_set == 1, "the badge goes off, the time starts at 0");
}

static void off_by_command(void)
{
	next_start(goes_off_by_command);
	next_start(disturbed);
	next_start(key1_held);
}

static void goes_off_without_key1(void)
{
	run(4000);
	send(still(1));
	run(1000);
	select_off();
	press(&key2, HOLD);
	check(seen.power_off && badge_cfg.key1_pin == KEY1_UNKNOWN, "off, and KEY1 is not known");
}

/* Nobody could know how to switch it on again then, so anything will do */
static void on_without_key1(void)
{
	next_start(goes_off_without_key1);
	next_start(just_starts);
}

/* The wrong pin was learned and looks pressed or not, KEY2 must work anyway */
static void wrong_key1_pressed(void)
{
	board.tied_low[0] = 1u << 6;
	run(1000);
	comes_on();
}

static void learns_wrong_key1(void)
{
	start_with_message();
	badge_cfg.key1_pin = 6;
	cfg_writeflash_def(&badge_cfg);
	switch_off();
	run(100);
}

static void wrong_key1(void)
{
	next_start(learns_wrong_key1);
	next_start(disturbed);
	next_start(key2_twice);
	next_start(learns_wrong_key1);
	next_start(wrong_key1_pressed);
}

/* Whatever was in the flash before does not keep the badge from starting */
static void sends_message(void)
{
	start_with_message();
}

static void old_flash(void)
{
	next_start(sends_message);
	srand(turn);
	for (int i = 0; i < 0x100; i++)
		flash[0x7C00 + i] = turn == 0 ? 0 : turn == 1 ? 0xA1 : rand();
	next_start(just_starts);
	next_start(goes_off);
	next_start(disturbed);
	next_start(key1_held);
}

static void boot_splash(void)
{
	struct message *message = still(1);
	memcpy(flash, message->data, message->len);
	run(800); // after the battery display, during the optional splash
#if BADGE_SPLASH
	check(mode != NORMAL && pixels() > 0, "the startup animation is visible");
#else
	check(mode == NORMAL, "Play starts without waiting for a splash");
#endif
	run(350);
	check(shows(1) == !BADGE_SPLASH, "only the splash delays saved playback");
	run(3000);
	check(mode == NORMAL && shows(1), "boot finishes on the saved picture");
}

static void start_on_charger(void)
{
	memcpy(flash, still(1)->data, still(1)->len);
	board.charging = true;
	start();
	check(mode == NORMAL && shows(1), "the message is there on the charger too");
}

static void bootloader(void)
{
	start_with_message();
	press(&key2, 2700);
	check(seen.bootloader && !seen.old_jump, "holding KEY2 for 3 s leads to the bootloader");
}

/* The main loop is busy while a game shows its end screen, and the key is released and
 * pressed again meanwhile. Those are two presses of 1.9 s and not a long one. */
static void busy_main_loop(void)
{
	static const struct { bool down; int scans; } busy[] = { { true, 10 }, { false, 30 }, { true, 10 } };

	start_with_message();
	key2 = true;
	run(1700);
	for (int i = 0; i < 3; i++) {
		key2 = busy[i].down;
		for (int n = 0; n < busy[i].scans; n++)
			TMR3_IRQHandler();
	}
	run(1700);
	key2 = false;
	run(1000);
	check(!seen.bootloader, "two presses are not a long one");
	press(&key2, 2700);
	check(seen.bootloader, "a long press still leads to the bootloader");
}

static void watchdog(void)
{
	start_with_message();
	run(120000);
	check(!seen.restart, "runs for 2 minutes without a restart");
	for (int i = 0; i < 29 * 50; i++)
		TMR3_IRQHandler();
	check(!seen.restart, "a main loop that hangs for 29 s is fine");
	for (int i = 0; i < 2 * 50; i++)
		TMR3_IRQHandler();
	check(seen.restart, "after 30 s the badge restarts");
}

/* Messages -------------------------------------------------------------------------- */

static struct message *two_pictures(void)
{
	static struct message m;
	uint16_t columns[2 * LED_COLS];

	message_start(&m);
	for (int part = 1; part <= 2; part++) {
		picture(part, columns);
		picture(part, columns + LED_COLS);
		message_add(&m, FIXED, columns, 2 * LED_COLS);
	}
	return &m;
}

static bool shows_both(void)
{
	bool first = false, second = false;

	for (int i = 0; i < 800; i++) {
		run(50);
		first |= shows(1);
		second |= shows(2);
	}
	return first && second;
}

static void two_parts(void)
{
	start();
	press(&key2, TAP); // stops at one part
	run(300);
	send(two_pictures());
	check(shows_both(), "a new message shows all its parts again");
}

static void key_while_starting(void)
{
	memcpy(flash, two_pictures()->data, two_pictures()->len);
	run(200); // battery display, before Play even with the splash disabled
	press(&key2, TAP);
	run(4000);
	press(&key2, HOLD);
	check(mode == MENU, "holding KEY2 opens the menu");
	run(11000);
	check(shows_both(), "a key that was pressed during the start does not count later");
}

static void width_41(void)
{
	static struct message m;
	uint16_t columns[LED_COLS];
	int blank = 0;

	start();
	picture(1, columns);
	message_start(&m);
	message_add(&m, FIXED, columns, 41);
	send(&m);
	run(1000);
	for (int i = 0; i < 600; i++) {
		run(50);
		blank += pixels() == 0;
	}
	check(blank == 0, "41 columns do not blink");
}

static void blank_messages(void)
{
	static struct message m;
	uint16_t columns[8] = { 0 };

	start_with_message();
	message_start(&m);
	message_add(&m, FIXED, columns, 8);
	send(&m);
	run(1000);
	check(pixels() == 0, "a blank message clears the display");
	message_start(&m);
	check(send(&m) == 0, "a message without any part does no harm");
	run(2000);
	check(pixels() == 0, "the display stays dark");
	send(still(2));
	run(1000);
	check(shows(2), "the next message is displayed");
}

static void oversized(void)
{
	static struct message m;
	static uint16_t columns[8 * 900];

	for (int i = 0; i < 8 * 900; i++)
		columns[i] = 0x7FF;
	start_with_message();
	message_start(&m);
	message_add(&m, LEFT, columns, 8 * (LEGACY_MAX_CHUNKS + 1));
	check(send(&m) != 0, "a message that is too large is rejected");
	message_start(&m);
	for (int part = 0; part < 6; part++)
		message_add(&m, LEFT, columns, 8 * 900);
	check(send(&m) != 0, "a very large one too");
	run(1000);
	check(shows(1), "the old message stays");

	message_start(&m);
	message_add(&m, LEFT, columns, 8 * LEGACY_MAX_CHUNKS);
	for (int i = 0; i < 8; i++) {
		check(send(&m) == 0, "the largest one that fits is accepted");
		run(1500);
	}
	send(still(2));
	run(1000);
	check(shows(2), "a normal message works afterwards");
}

static void stream_picture(int number)
{
	uint16_t columns[LED_COLS];
	uint8_t packet[1 + sizeof(columns)] = { 0x03 };
	picture(number, columns);
	memcpy(packet + 1, columns, sizeof(columns));
	seen.answer = -1;
	ng_parse(packet, sizeof(packet));
	check(seen.answer == 0, "full live frame acknowledged");
}

static void streaming(void)
{
	start_with_message();
	check(command("02") == 0xff && command("02 02") == 0xff, "invalid stream commands rejected");
	check(command("03 01 00") == 0xff, "no frames before start");
	check(command("02 00") == 0, "streaming on");
	stream_picture(2);
	run(15000);
	check(mode == NORMAL && shows(2), "a static stream overrides the saved picture without a heartbeat");

	press(&key1, TAP);
	check(mode == MENU && line_is(">PLAY LIVE", 0), "tapping KEY1 opens the menu at Play");
	stream_picture(3);
	stream_picture(4);
	check(line_is(">PLAY LIVE", 0) && line_is(" BLUETOOTH", 6), "live frames leave both rows intact");
	press(&key2, HOLD);
	check(mode == NORMAL && shows(4), "Play immediately shows only the newest frame");

	press(&key2, TAP);
	check(mode == MENU && line_is(">PLAY LIVE", 0), "tapping KEY2 opens the menu too");
	press(&key2, TAP);
	check(line_is(">BLUETOOTH", 6), "menu navigation still works");
	for (int i = 0; i < 9; i++) {
		stream_picture(5 + i);
		run(1000);
	}
	check(mode == MENU && line_is(">BLUETOOTH", 6), "the stream leaves the cursor alone");
	run(1500);
	check(mode == NORMAL && shows(13), "only key presses reset the menu timeout");

	press(&key1, HOLD);
	check(mode == MENU, "holding KEY1 opens the menu");
	press(&key1, HOLD);
	check(mode == NORMAL && shows(13), "an unchanged frame is restored without another packet");
	check(send(still(7)) == 0, "new saved picture accepted while streaming");
	run(1000);
	check(shows(13), "saving a message does not replace the live frame");
	check(command("02 01") == 0, "streaming off");
	run(1000);
	check(shows(7), "the latest saved picture is back");
	press(&key2, TAP);
	check(mode == NORMAL, "saved animation controls restored");
}

static void stream_first_key(void)
{
	run(4000); // fresh badge, before KEY1 has been learned
	check(command("02 00") == 0, "start before first KEY1 press");
	stream_picture(2);
	run(100);
	press(&key1, 300);
	check(btn_key1_known() && mode == MENU && line_is(">PLAY LIVE", 0),
	      "the first KEY1 press learns the key and opens the menu");
}

static void stream_menu(void)
{
	start_with_message();
	press(&key2, HOLD);
	check(command("02 00") == 0, "start while the menu is open");
	stream_picture(2);
	run(100);
	check(mode == MENU && line_is(">PLAY LIVE", 0), "a new stream updates the Play label in place");
	check(command("02 01") == 0, "stop in menu");
	run(100);
	check(mode == MENU && line_is(">PLAY", 0), "stopping leaves the menu open");
	press(&key2, HOLD);
	run(1000);
	check(mode == NORMAL && shows(1), "Play falls back to saved content after a stop");

	check(command("02 00") == 0, "stream again");
	stream_picture(3);
	run(100);
	press(&key2, HOLD);
	check(mode == MENU && line_is(">PLAY LIVE", 0), "holding KEY2 still opens the menu");
	stream_stop(); // link lost
	run(100);
	check(mode == MENU && line_is(">PLAY", 0), "link loss removes LIVE without closing the menu");
	check(command("03 ff 07") == 0xff, "late frames are rejected");
	check(command("02 00") == 0 && command("03 01 00") == 0, "reconnect with a partial first frame");
	run(100);
	check(mode == MENU && line_is(">PLAY LIVE", 0), "reconnect leaves the menu open");
	press(&key1, HOLD);
	check(mode == NORMAL && pixels() == 1 && fb[0] == 1, "no pixels left from the previous session");
	stream_stop();
	run(1000);
	check(mode == NORMAL && shows(1), "link loss in Play restores the saved picture");
}

#if BADGE_CLOCK
static void stream_clock(void)
{
	start_with_message();
	check(command("02 00") == 0, "streaming on");
	stream_picture(2);
	run(100);
	open_entry(ENTRY_CLOCK);
	stream_picture(3);
	check(line_is(">TIME", 0), "frames leave submenus alone");
	press(&key2, HOLD);
	run(1100);
	uint16_t clock[LED_COLS];
	memcpy(clock, (const void *)fb, sizeof(clock));
	stream_picture(4);
	check(!memcmp(clock, (const void *)fb, sizeof(clock)), "frames leave the clock alone");
	press(&key2, HOLD);
	run(11000);
	check(mode == NORMAL && shows(4), "returning from the clock restores live playback");
}
#endif

/* Settings --------------------------------------------------------------------------- */

static void settings(void)
{
	start_with_message();
	check(command("08 01 03") == 0 && command("06") == 0, "brightness 3 saved");
	check(command("08 01 01") == 0 && command("06") == 0, "brightness 1 saved over it");
	data_write_highscore(42);
}

static void settings_after_restart(void)
{
	start();
	check(badge_cfg.led_brightness == 1, "brightness is 1 after a restart");
	check(data_read_highscore() == 42, "the high score is still there");
	check(badge_cfg.ble_always_on == 1, "Bluetooth stays on");
	check(shows(1), "the message is back after a restart");
}

/* Keys -------------------------------------------------------------------------------- */

static void quick_taps(void)
{
	start_with_message();
	press(&key2, HOLD);
	for (int i = 0; i < ENTRY_OFF; i++) {
		key2 = true;
		run(80);
		key2 = false;
		run(80);
	}
	run(200);
	press(&key2, HOLD);
	check(seen.power_off, "quick taps lead to OFF");
}

static void bouncing_key(void)
{
	int before;

	start_with_message();
	press(&key2, HOLD);
	before = pixels();
	for (int i = 0; i < 40; i++) {
		key2 = i & 1;
		run(3);
	}
	key2 = true;
	run(150);
	for (int i = 0; i < 10; i++) {
		key2 = i & 1;
		run(3);
	}
	key2 = false;
	run(400);
	check(pixels() == before && !(fb[0] & 0x1F) && fb[0] & 0x7C0,
			"a bouncing key counts once, the arrow is in the second line");
}

/* KEY1 is found on every free pin, whatever it connects the pin to and whether there
 * is a resistor on the board or not */
static void wire_key1(void)
{
	static const struct { int port, pin; } pins[11] = {
		{ 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 6 }, { 0, 7 }, { 0, 8 }, { 0, 9 },
		{ 0, 13 }, { 0, 14 }, { 1, 16 }, { 1, 17 },
	};

	board.port = pins[turn / 4].port;
	board.pin = pins[turn / 4].pin;
	board.to_supply = turn & 1;
	if (turn & 2)
		(board.to_supply ? board.tied_low : board.tied_high)[board.port] = 1u << board.pin;
}

/* What the pins do while the badge is off. None may float, and nothing but the keys may
 * wake it up. */
static void off_pins(void)
{
	uint32_t a = 0xFFFF & ~GPIO_Pin_5, b = 0xFFFFFF & ~(GPIO_Pin_10 | GPIO_Pin_11);
	uint32_t key, leds_a = 0x9C10, leds_b = 0x3CF3FF;

	wire_key1();
	board.tied_low[0] |= turn < 4 ? GPIO_Pin_7 : 0; // a pin that is connected to ground
	start();
	check(badge_cfg.key1_pin == board.pin, "KEY1 is known");
	select_off();
	press(&key2, HOLD);
	check(seen.power_off, "the badge is off");

	check((pins[0].up ^ pins[0].down) == a && (pins[1].up ^ pins[1].down) == b,
			"all pins have a resistor, but not the ones of the battery and of USB");
	check((pins[0].up & leds_a) == leds_a && (pins[1].up & leds_b) == leds_b,
			"the pins of the LEDs all have the same level");
	check(!(pins[0].up & board.tied_low[0] & GPIO_Pin_7), "no current flows for nothing");

	key = board.port == 0 ? 1u << board.pin : 0;
	check(pins[0].rise == (board.to_supply ? key : 0) && pins[0].fall == (board.to_supply ? 0 : key),
			"on PA only KEY1 wakes the badge up, and when it is pressed");
	check(pins[board.port].up >> board.pin & 1 ? !board.to_supply : board.to_supply,
			"the resistor pulls KEY1 the other way");
	check(pins[1].rise == GPIO_Pin_22 && !pins[1].fall, "on PB only KEY2 does, when it is released");
	check(seen.off_irqs == (1 << GPIO_A_IRQn | 1 << GPIO_B_IRQn), "no other interrupt is left");
}

/* As long as KEY1 is not known, KEY1 of an older board and the charging cable do too */
static void off_pins_without_key1(void)
{
	goes_off_without_key1();
	check(pins[0].rise == GPIO_Pin_1 && pins[0].fall == GPIO_Pin_0, "PA1 and the cable");
	check(pins[1].rise == GPIO_Pin_22 && !pins[1].fall, "and KEY2");
}

static void find_key1(void)
{
	int off, animation;

	wire_key1();
	run(4000);
	send(still(1));
	run(1500);
	press(&key2, TAP);
	check(badge_cfg.key1_pin == KEY1_UNKNOWN, "KEY1 is not known at first");
	press(&key1, 80);
	check(badge_cfg.key1_pin == board.pin && badge_cfg.key1_high == board.to_supply,
			"a short press is enough to find it");
	check(!shows(1) && pixels() > 30, "KEY1 OK is on the display");
	run(3000);
	check(shows(1), "then the message is back");

	press(&key2, HOLD);
	press(&key1, TAP);
	off = pixels();
	press(&key2, TAP);
	animation = pixels();
	press(&key1, TAP);
	check(off == pixels() && off != animation, "KEY1 goes up in the menu, KEY2 down");
	if (turn == 0) { // once is enough, the badge has to go on
		press(&key1, HOLD);
		check(seen.power_off, "KEY1 opens an entry");
	}
}

static void find_key1_after_restart(void)
{
	int before;

	wire_key1();
	key1 = turn == 0; // it was switched off
	run(1000);
	key1 = false;
	run(4000);
	check(shows(1), "message is on the display");
	press(&key2, HOLD);
	before = pixels();
	press(&key1, TAP);
	check(mode == MENU && pixels() != before, "KEY1 is still known after a restart");
}

static void key1_query(void)
{
	board.pin = 13;
	run(4000);
	check(command("08 02") == 0x7F, "KEY1 is not known");
	press(&key1, TAP);
	check(command("08 02") == 13, "it is on PA13 and active low");
}

static void key1_held_at_start(void)
{
	key1 = true;
	run(4000);
	key1 = false;
	run(3000);
	check(badge_cfg.key1_pin == KEY1_UNKNOWN, "a key held at the start is not learned");
	run(3000);
	press(&key1, TAP);
	check(badge_cfg.key1_pin == 1, "the next press is");
}

static void key1_held_long(void)
{
	run(4000);
	press(&key1, 7000);
	run(6000);
	check(badge_cfg.key1_pin == KEY1_UNKNOWN, "7 s are not a key press");
	press(&key1, TAP);
	check(badge_cfg.key1_pin == 1, "the next short one is");
}

static void key1_on_two_pins(void)
{
	board.also = 6;
	run(4000);
	press(&key1, TAP);
	check(badge_cfg.key1_pin == 1 || badge_cfg.key1_pin == 6, "either pin will do");
}

/* A pin that tells whether the cable is plugged in */
static void key1_is_no_cable(void)
{
	board.pin = 13;
	for (int plugged = 1; plugged >= -1; plugged--) {
		board.tied_high[0] = plugged ? 1u << 6 : 0;
		board.tied_low[0] = plugged ? 0 : 1u << 6;
		run(8000);
		check(badge_cfg.key1_pin == KEY1_UNKNOWN, "the cable is not taken for KEY1");
	}
	press(&key1, TAP);
	check(badge_cfg.key1_pin == 13, "KEY1 is found afterwards");
}

static void key1_with_noise(void)
{
	board.pin = 13;
	board.noisy[0] = 1u << 7;
	run(4000);
	press(&key1, TAP);
	check(badge_cfg.key1_pin == 13, "a noisy pin does not get in the way");
}

/* The wrong pin was saved and looks pressed all the time */
static void key1_wrong(void)
{
	board.pin = 13;
	board.tied_low[0] = 1u << 6;
	run(4000);
	badge_cfg.key1_pin = 6;
	badge_cfg.key1_high = 0;
	btn_key1_set(6, 0);
	send(still(1));
	run(15000);
	check(shows(1), "the message is displayed anyway");
	check(command("08 03") == 0 && command("08 02") == 0x7F, "the pin can be forgotten");
	run(6000);
	press(&key1, TAP);
	check(command("08 02") == 13, "then KEY1 is found");
}

static void key1_stuck(void)
{
	run(4000);
	board.tied_low[0] = 1u << 6;
	btn_key1_set(6, 0);
	run(14000);
	select_off();
	press(&key2, HOLD);
	run(6000);
	check(seen.power_off, "OFF works when KEY1 looks pressed all the time");
}

static void without_key1(void)
{
	run(4000);
	send(still(1));
	run(1000);
	select_off();
	press(&key2, HOLD);
	check(seen.power_off, "OFF works with KEY2 alone");
}

const struct test tests[] = {
	{ "display_timer", display_timer },
	{ "menu", menu },
	{ "menu_options", menu_options },
	{ "boot_splash", boot_splash },
	{ "pairing", pairing },
#if BADGE_CLOCK
	{ "clock", clock_mode },
#endif
#if BADGE_GAMES
	{ "games", games },
#endif
    { "secure_pairing", pairing_setup, pairing_restart },
    { "provider", provider_setup },
    { "storage", storage_bounds },
    { "migration", migrate_security },
	{ "off_with_key1", off_with_key1 },
	{ "off_with_key2", off_with_key2 },
	{ "off_and_on", off_and_on },
	{ "on_with_menu", on_with_menu, NULL, 2 },
	{ "off_log", off_log },
	{ "off_log_full", off_log_full },
	{ "off_by_command", off_by_command },
	{ "on_without_key1", on_without_key1 },
	{ "wrong_key1", wrong_key1 },
	{ "old_flash", old_flash, NULL, 20 },
	{ "off_pins", off_pins, NULL, 44 },
	{ "off_pins_without_key1", off_pins_without_key1 },
	{ "start_on_charger", start_on_charger },
	{ "bootloader", bootloader },
	{ "busy_main_loop", busy_main_loop },
	{ "watchdog", watchdog },
	{ "two_parts", two_parts },
	{ "key_while_starting", key_while_starting },
	{ "width_41", width_41 },
	{ "blank_messages", blank_messages },
	{ "oversized", oversized },
	{ "streaming", streaming },
	{ "stream_first_key", stream_first_key },
	{ "stream_menu", stream_menu },
#if BADGE_CLOCK
	{ "stream_clock", stream_clock },
#endif
	{ "settings", settings, settings_after_restart },
	{ "quick_taps", quick_taps },
	{ "bouncing_key", bouncing_key },
	{ "find_key1", find_key1, find_key1_after_restart, 44 },
	{ "key1_query", key1_query },
	{ "key1_held_at_start", key1_held_at_start },
	{ "key1_held_long", key1_held_long },
	{ "key1_on_two_pins", key1_on_two_pins },
	{ "key1_is_no_cable", key1_is_no_cable },
	{ "key1_with_noise", key1_with_noise },
	{ "key1_wrong", key1_wrong },
	{ "key1_stuck", key1_stuck },
	{ "without_key1", without_key1 },
	{ 0 },
};
