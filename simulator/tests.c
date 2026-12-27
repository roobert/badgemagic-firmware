#include <stdio.h>
#include <string.h>

#include "sim.h"

/* Entries of the menu */
enum { ENTRY_ANIMATION, ENTRY_PAIRING, ENTRY_CLOCK, ENTRY_GAMES, ENTRY_SECURITY, ENTRY_OFF };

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
	open_entry(ENTRY_PAIRING);
	check(mode == DOWNLOAD, "BT-PAIRING opens");
	run(1500);
	press(&key1, TAP);
	check(seen.advertising, "Bluetooth is on");
	run(12000);
	check(mode == NORMAL && shows(1), "after 10 s the message is back");
	check(seen.advertising, "Bluetooth stays on");

	open_entry(ENTRY_PAIRING);
	check(send(still(2)) == 0, "a message is accepted in BT-PAIRING");
	run(1000);
	check(shows(2), "and displayed");
}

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

static void pin(void)
{
	uint8_t packet[16] = "0000";
	bool unlocked = false;

	start();
	open_entry(ENTRY_SECURITY);
	press(&key2, TAP); // the arrow starts at DISABLE, the current state
	press(&key2, HOLD);
	check(badge_cfg.ble_security == 1, "SECURITY is on");
	check(send(still(1)) != 0, "a message without the PIN is rejected");
	check(legacy_ble_rx(packet, 16) != 0, "0000 is not the PIN");

	run(12000);
	open_entry(ENTRY_PAIRING);
	run(20000);
	check(mode == DOWNLOAD, "the PIN stays on the display");
	for (int i = 0; i < 10000 && !unlocked; i++) {
		snprintf((char *)packet, sizeof(packet), "%04d", i);
		unlocked = legacy_ble_rx(packet, 16) == 0;
	}
	check(unlocked && send(still(1)) == 0, "with the PIN the message is accepted");
	run(1000);
	check(shows(1), "and displayed");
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

static void two_parts(void)
{
	static struct message m;
	uint16_t columns[2 * LED_COLS];
	bool first = false, second = false;

	message_start(&m);
	for (int part = 1; part <= 2; part++) {
		picture(part, columns);
		picture(part, columns + LED_COLS);
		message_add(&m, FIXED, columns, 2 * LED_COLS);
	}
	start();
	press(&key2, TAP); // stops at one part
	run(300);
	send(&m);
	for (int i = 0; i < 800; i++) {
		run(50);
		first |= shows(1);
		second |= shows(2);
	}
	check(first && second, "a new message shows all its parts again");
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

static void streaming(void)
{
	char frame[200] = "03";
	bool steady = true;

	start_with_message();
	press(&key2, HOLD);
	check(command("02 00") == 0, "streaming on");
	for (int x = 0; x < LED_COLS; x++)
		strcat(frame, "5505");
	check(command(frame) == 0, "frame accepted");
	for (int i = 0; i < 30; i++) {
		run(500);
		steady &= (fb[7] & 0x7FF) == 0x555;
	}
	check(steady, "it stays for 15 s, the menu does not get in the way");
	check(command("02 01") == 0, "streaming off");
	run(1000);
	check(shows(1), "the message is back");
}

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
	check(seen.power_off, "five quick taps lead to OFF");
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
	run(5000);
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
	{ "menu", menu },
	{ "pairing", pairing },
	{ "clock", clock_mode },
	{ "games", games },
	{ "pin", pin },
	{ "off_with_key1", off_with_key1 },
	{ "off_with_key2", off_with_key2 },
	{ "start_on_charger", start_on_charger },
	{ "bootloader", bootloader },
	{ "busy_main_loop", busy_main_loop },
	{ "watchdog", watchdog },
	{ "two_parts", two_parts },
	{ "width_41", width_41 },
	{ "blank_messages", blank_messages },
	{ "oversized", oversized },
	{ "streaming", streaming },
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
