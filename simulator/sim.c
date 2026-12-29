#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "sim.h"
#include "util.h"

int failures, turn;
static bool verbose;

static void print_display(void)
{
	for (int y = 0; y < LED_ROWS; y++) {
		printf("            ");
		for (int x = 0; x < LED_COLS; x++)
			printf("%s", fb[x] >> y & 1 ? "█" : "·");
		printf("\n");
	}
}

void check(bool ok, const char *what)
{
	if (!ok || verbose)
		printf("    %s  %s\n", ok ? "ok    " : "FAILED", what);
	if (!ok && failures++ == 0)
		print_display();
}

/* Keys --------------------------------------------------------------------------- */

void press(volatile bool *key, int ms)
{
	*key = true;
	run(ms);
	*key = false;
	run(300);
}

void start(void)
{
	run(4000);
	if (badge_cfg.key1_pin == KEY1_UNKNOWN) {
		press(&key1, 300);
		run(3000);
	}
}

void open_entry(int entry)
{
	press(&key2, HOLD);
	while (entry--)
		press(&key2, TAP);
	press(&key2, HOLD);
}

/* Display ------------------------------------------------------------------------- */

int pixels(void)
{
	int count = 0;

	for (int x = 0; x < LED_COLS; x++)
		count += __builtin_popcount(fb[x] & 0x7FF);
	return count;
}

bool shows(int number)
{
	uint16_t columns[LED_COLS];

	picture(number, columns);
	for (int x = 0; x < LED_COLS; x++)
		if ((fb[x] & 0x7FF) != columns[x])
			return false;
	return true;
}

bool shows_text(char *text, int column, int row)
{
	uint16_t expected[LED_COLS] = { 0 };

	fb_displays(text, strlen(text), column, row, expected);
	for (int x = 0; x < LED_COLS; x++)
		if ((fb[x] ^ expected[x]) & 0x7FF)
			return false;
	return true;
}

/* Messages ------------------------------------------------------------------------ */

void picture(int number, uint16_t *columns)
{
	for (int x = 0; x < LED_COLS; x++) {
		uint32_t mix = (x + 1) * (number + 3) * 2654435761u;
		columns[x] = (mix >> 12 & 0x7FF) | 1 << x % LED_ROWS; // no column is blank
	}
}

void message_start(struct message *m)
{
	memset(m->data, 0, LEGACY_HEADER_SIZE);
	memcpy(m->data, "wang", 4);
	m->len = LEGACY_HEADER_SIZE;
	m->parts = 0;
}

void message_add(struct message *m, int animation, const uint16_t *columns, int count)
{
	data_legacy_t *header = (data_legacy_t *)m->data;
	int chunks = (count + 7) / 8;

	header->modes[m->parts] = 4 << 4 | animation; // medium speed
	header->sizes[m->parts] = bswap16(chunks);
	m->parts++;

	// 8 columns after each other, each as 11 rows of 8 pixels
	for (int start = 0; start < chunks * 8; start += 8) {
		for (int y = 0; y < LED_ROWS; y++) {
			uint8_t row = 0;
			for (int x = start; x < start + 8 && x < count; x++)
				row |= (columns[x] >> y & 1) << (7 - x % 8);
			m->data[m->len++] = row;
		}
	}
}

/* 44 columns do not fit into steps of 8, so the picture is sent twice and the badge
 * changes between two equal ones */
struct message *still(int number)
{
	static struct message m;
	uint16_t columns[2 * LED_COLS];

	picture(number, columns);
	picture(number, columns + LED_COLS);
	message_start(&m);
	message_add(&m, FIXED, columns, 2 * LED_COLS);
	return &m;
}

int send(const struct message *m)
{
	for (int at = 0; at < m->len; at += LEGACY_TRANSFER_WIDTH) {
		uint8_t packet[LEGACY_TRANSFER_WIDTH] = { 0 };
		int left = m->len - at;
		memcpy(packet, m->data + at, left < (int)sizeof(packet) ? left : (int)sizeof(packet));
		int error = legacy_ble_rx(packet, sizeof(packet));
		if (error)
			return error;
	}
	return 0;
}

int command(const char *hex)
{
	uint8_t bytes[128];
	unsigned int byte;
	int count = 0, read;

	while (sscanf(hex, "%2x%n", &byte, &read) == 1) {
		bytes[count++] = byte;
		hex += read;
	}
	seen.answer = -1;
	seen.data_len = 0;
	ng_parse(bytes, count);
	return seen.answer;
}

/* Running the tests ---------------------------------------------------------------- */

static bool passes(void (*function)(void))
{
	int status;

	fflush(stdout);
	if (fork() == 0) {
		alarm(60);
		function();
		check(heap_errors() == 0, "no mistakes on the heap");
		check(seen.no_task == 0, "no call for a task that does not exist");
		fflush(stdout);
		_exit(failures != 0);
	}
	wait(&status);
	if (WIFSIGNALED(status))
		printf("    FAILED  ended by signal %d\n", WTERMSIG(status));
	return status == 0;
}

void next_start(void (*part)(void))
{
	if (!passes(part))
		failures++;
}

static bool run_test(const struct test *t)
{
	bool ok = true;

	for (turn = 0; ok && turn < (t->turns ? t->turns : 1); turn++) {
		memset(flash, 0xFF, FLASH_SIZE);
		ok = passes(t->run) && (!t->after_restart || passes(t->after_restart));
	}
	printf("%s  %s\n", ok ? "ok    " : "FAILED", t->name);
	return ok;
}

int main(int argc, char **argv)
{
	int count = 0, failed = 0;

	flash = mmap(NULL, FLASH_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (argc == 2 && (!strcmp(argv[1], "live") || !strcmp(argv[1], "preview")))
		return live(!strcmp(argv[1], "preview"));

	if (argc > 1 && !strcmp(argv[1], "-v")) {
		verbose = true;
		argc--, argv++;
	}

	if (argc == 4 && !strcmp(argv[1], "random")) {
		memset(flash, 0xFF, FLASH_SIZE);
		random_test(atoi(argv[2]), atoi(argv[3]));
		check(heap_errors() == 0, "no mistakes on the heap");
		return failures != 0;
	}

	for (const struct test *t = tests; t->name; t++) {
		bool wanted = argc == 1;
		for (int i = 1; i < argc; i++)
			wanted |= !strcmp(argv[i], t->name);
		if (wanted) {
			count++;
			failed += !run_test(t);
		}
	}
	printf("%d tests, %d failed\n", count, failed);
	return failed || !count;
}
