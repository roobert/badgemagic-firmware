// One line in, one framebuffer out. Only this process runs firmware code.
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <time.h>
#include "sim.h"
#include "security.h"
#include "font.h"

static bool export_packets;
static struct message m;

static int decode_columns(const char *text, uint16_t *columns)
{
	int n = strlen(text);
	if (!n || n > BM_RAM_COLS * 3 || n % (3 * LED_COLS) ||
	    strspn(text, "0123456789abcdef") != n)
		return -1;
	for (int i = 0; i < n / 3; i++) {
		unsigned col;
		if (sscanf(text + i * 3, "%3x", &col) != 1 || col >= (1 << LED_ROWS))
			return -1;
		columns[i] = col;
	}
	return n / 3;
}

static int upload(const char *text, int animation, int pin)
{
	uint16_t columns[BM_RAM_COLS];
	int n = strlen(text);
	// Mode 10 carries three equal animation slots, selected slot first.
	int slots = animation == 10 ? 3 : 1;
	bool image = animation == 9 || slots == 3;
	if (image) {
		n = decode_columns(text, columns);
		if (n < 0 || (n > LED_COLS && n % (8 * slots)) || (slots == 3 && n % (LED_COLS * slots))) return -1;
		animation = n == LED_COLS ? FIXED : ANIMATION;
	} else {
		if (!n || n > BM_RAM_COLS / 6 || animation < LEFT || animation > LASER)
			return -1;
		for (int i = 0; i < n; ++i) {
			unsigned char c = text[i];
			if (c < 32 || c > 126) return -1;
			for (int j = 0; j < 6; ++j)
				columns[i*6+j] = font5x7[c-32][j] << 2;
		}
		n *= 6;
	}
	if (!pin_authorized() && pin >= 0 && pin <= 9999) {
		uint8_t code[LEGACY_TRANSFER_WIDTH] = {0};
		snprintf((char *)code, sizeof(code), "%04d", pin);
		if (legacy_ble_rx(code, sizeof(code)))
			return -5;
	}
	message_start(&m);
	for (int i = 0; i < slots; i++) {
		message_add(&m, animation, columns + i * (n / slots), n / slots);
		if (image && animation == ANIMATION)
			m.data[8 + i] = (7 << 4) | ANIMATION;
	}
	data_legacy_t *header = (data_legacy_t *)m.data;
	time_t t = time(NULL);
	struct tm *clock = localtime(&t);
	header->timestamp[3] = clock->tm_hour;
	header->timestamp[4] = clock->tm_min;
	header->timestamp[5] = clock->tm_sec;
	return send(&m);
}

enum { REBOOT = 10, WAKE1, WAKE2, FRESH };

static void frame(int result, bool upload_ok)
{
	int state = seen.power_off ? 6 : seen.bootloader ? 7 : seen.restart ? 8 : mode;
	printf("%d %d %d %d %d ", state, result, pin_authorized() ? 0 : badge_cfg.ble_security, heap_peak(), heap_errors());
	for (int i = 0; i < LED_COLS; i++) {
		unsigned bits = fb[i] & 0x7ff;
		if (state == 6 || state == 8) bits = 0;
		if (state == 7) bits = i == LED_COLS/2 ? 1 << (LED_ROWS/2) : 0;
		printf("%03x", bits);
	}
	if (export_packets && upload_ok) {
		putchar(' ');
		for (int i = 0; i < m.len || i % LEGACY_TRANSFER_WIDTH; i++)
			printf("%02x", i < m.len ? m.data[i] : 0);
	}
	puts("");
	fflush(stdout);
}

static int session(int reason)
{
	if (reason == FRESH) {
		memset(flash, 0xff, FLASH_SIZE);
		start(); // same first-boot key discovery as the tests
		upload("HELLO", FIXED, -1);
		run(500);
	} else if (reason == REBOOT) {
		run(4000);
	} else {
		key1 = reason == WAKE1;
		key2 = reason == WAKE2;
		run(20);
	}
	char line[BM_RAM_COLS * 3 + 128];
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\r\n")] = 0;
		int ms, keys, anim, pin, at = 0;
		if (!strcmp(line, "reset") || !strcmp(line, "clear")) {
			frame(0, false);
			return line[0] == 'r' ? REBOOT : FRESH;
		}
		// tick milliseconds, key mask, animation (-1 for no upload), PIN, text
		if (sscanf(line, "%d %d %d %d%n", &ms, &keys, &anim, &pin, &at) != 4 ||
		    ms < 0 || ms > 30000) {
			frame(-1, false);
			continue;
		}
		key1 = keys & 1;
		key2 = keys & 2;
		if (seen.power_off && (key1 || key2)) {
			frame(0, false);
			return key1 ? WAKE1 : WAKE2;
		}
		int result = 0;
		if (seen.bootloader || seen.power_off || seen.restart) {
			if (anim >= 0) result = -6;
		} else {
			if (anim >= 0)
				result = upload(line[at] == ' ' ? line+at+1 : "", anim, pin);
			if (ms) run(ms);
		}
		frame(result, anim >= 0 && result == 0);
		if (seen.restart) return REBOOT;
	}
	return 0;
}

// A fresh child resets all firmware globals, keeping only shared data flash.
int live(bool packets)
{
	export_packets = packets;
	if (flash == MAP_FAILED) return 1;
	setvbuf(stdin, NULL, _IONBF, 0);
	unsetenv("SIM_LOG");
	int reason = FRESH;
	while (reason) {
		pid_t child = fork();
		if (child < 0) return 1;
		if (!child) _exit(session(reason));
		int status;
		if (waitpid(child, &status, 0) < 0 || !WIFEXITED(status)) return 1;
		reason = WEXITSTATUS(status);
		if (reason && (reason < REBOOT || reason > FRESH)) return 1;
	}
	return 0;
}
