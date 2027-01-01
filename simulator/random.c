/* Random messages, key presses and commands. Every message that the badge accepts is
 * compared pixel by pixel with what it then has in its memory. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim.h"

static struct {
	int compared, too_large, without_pin, cut_off;
} count;

static void random_wiring(void)
{
	static const struct { int port, pin; } pins[] = {
		{ 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 6 }, { 0, 7 }, { 0, 8 }, { 0, 9 },
		{ 0, 13 }, { 0, 14 }, { 1, 16 }, { 1, 17 },
	};
	int i = rand() % 11;

	board.port = pins[i].port;
	board.pin = pins[i].pin;
	board.to_supply = rand() % 2;
}

/* Does the badge have exactly this message in its memory? */
static bool stored(const struct message *m)
{
	const data_legacy_t *header = (const data_legacy_t *)m->data;
	const uint8_t *chunk = m->data + LEGACY_HEADER_SIZE;
	bm_t *bm = bmlist_head();
	bool any = false;

	for (int part = 0; part < 8; part++) {
		int chunks = bswap16(header->sizes[part]);
		if (!chunks)
			continue;
		if (bm->width != chunks * 8 || bm->modes != header->modes[part]
				|| !bm->is_flash != !(header->flash >> part & 1)
				|| !bm->is_marquee != !(header->marquee >> part & 1))
			return false;
		for (int c = 0; c < chunks; c++, chunk += LED_ROWS)
			for (int y = 0; y < LED_ROWS; y++)
				for (int x = 0; x < 8; x++)
					if ((bm->buf[c * 8 + x] >> y & 1) != (chunk[y] >> (7 - x) & 1))
						return false;
		bm = bm->next;
		any = true;
	}
	return !any || bm == bmlist_head(); // nothing left over
}

static void random_message(void)
{
	static struct message m;
	data_legacy_t *header = (data_legacy_t *)m.data;
	int kind = rand() % 62;
	bool usb = kind < 12, large = kind >= 45 && kind < 52;
	bool cut_off = kind >= 52 && kind < 58, more = kind >= 58;
	int parts = 1 + rand() % 8, left = LEGACY_MAX_CHUNKS, chunks = 0;

	message_start(&m);
	header->flash = rand();
	header->marquee = rand();
	for (int part = 0; part < parts; part++) {
		int size = large ? rand() % 900 : rand() % (rand() % 4 ? 12 : LEGACY_MAX_CHUNKS + 1);
		if (!large && size > left)
			size = left;
		left -= size;
		chunks += size;
		header->sizes[part] = bswap16(size);
	}
	for (int part = 0; part < 8; part++)
		header->modes[part] = rand() % 8 << 4 | rand() % 9;
	header->timestamp[3] = rand() % 24;
	header->timestamp[4] = rand() % 60;
	header->timestamp[5] = rand() % 60;
	m.len += chunks * LED_ROWS;
	if (m.len > 60000)
		m.len = 60000;
	for (int i = LEGACY_HEADER_SIZE; i < m.len + 64; i++)
		m.data[i] = i < m.len ? rand() : 0;

	int width = usb ? 64 : LEGACY_TRANSFER_WIDTH;
	int packets = (m.len + width - 1) / width, error = 0;
	if (cut_off)
		packets = rand() % packets;
	for (int i = 0; i < packets && !error; i++)
		error = usb ? legacy_usb_rx(m.data + i * width, width)
			: legacy_ble_rx(m.data + i * width, width);

	if (chunks > LEGACY_MAX_CHUNKS && !badge_cfg.ble_security) {
		check(error || cut_off, "a message that is too large is rejected");
		count.too_large++;
	} else if (cut_off) {
		count.cut_off++;
	} else if (error) {
		check(badge_cfg.ble_security && !usb, "a good message is accepted");
		count.without_pin++;
	} else {
		for (int i = 0; more && i < 5; i++) {
			uint8_t packet[LEGACY_TRANSFER_WIDTH];
			for (unsigned int b = 0; b < sizeof(packet); b++)
				packet[b] = rand() | 1;
			check(legacy_ble_rx(packet, sizeof(packet)) < 0, "packets after the end are rejected");
		}
		run(5);
		if (mode != NORMAL)
			run(3500); // the end screen of a game
		if (mode != NORMAL)
			run(10500); // the menu
		check(mode == NORMAL, "the badge displays the message");
		check(stored(&m), "the message arrives as it was sent");
		count.compared++;
	}
	if (rand() % 2) {
		legacy_disconnect();
		stream_stop();
	}
}

static void random_keys(void)
{
	for (int presses = 1 + rand() % 6; presses; presses--)
		press(rand() % 3 ? &key2 : &key1,
				rand() % 3 ? 60 + rand() % 300 : 520 + rand() % 1200);
}

static void random_command(void)
{
	static const char *commands[] = {
		"08 01 00", "08 01 02", "06", "02 00", "02 01", "08 00 1e 00", "04 00 01",
		"00", "07", "ff", "03 ff 07 ff 07", "08 01", "04 01 41 42", "08 02",
	};

	command(commands[rand() % 14]);
}

void random_test(int rounds, int seed)
{
	srand(seed);
	random_wiring();
	board.ignore_off = true;
	start();

	for (int i = 0; i < rounds && failures < 5; i++) {
		int kind = rand() % 100;
		if (kind < 62)
			random_message();
		else if (kind < 88)
			random_keys();
		else
			random_command();
		run(rand() % (rand() % 5 ? 800 : 15000));

		badge_cfg.ble_always_on = 1;
		if (rand() % 4 == 0)
			badge_cfg.ble_security = 0;
		if (seen.restart || seen.bootloader) {
			printf("    round %d: restart %d, bootloader %d\n", i, seen.restart, seen.bootloader);
			check(false, "the badge keeps running");
			break;
		}
	}

	badge_cfg.ble_security = 0;
	// The last random command may have left a live frame overriding Play.
	check(command("02 01") == 0, "end any active stream before checking saved playback");
	check(send(still(1)) == 0, "a message is accepted after all this");
	run(1500);
	check(mode == NORMAL && shows(1), "and displayed");
	run(12000);
	check(shows(1), "and stays");
	printf("seed %d: %d messages compared, %d too large, %d without a trusted link, %d cut off, "
			"heap peak %d bytes, %d failures\n", seed, count.compared, count.too_large,
			count.without_pin, count.cut_off, heap_peak(), failures);
}
