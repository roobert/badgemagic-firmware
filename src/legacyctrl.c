#include "data.h"
#include "power.h"
#include "leddrv.h"
#include "debug.h"
#include "legacyctrl.h"
#include "config.h"
#include "CH58x_common.h"
#include "usb/usb.h"

static uint16_t auth_code = 0xFFFF; // no code shown yet, nothing matches
static uint8_t  authorized = 0;

void legacy_set_auth_code(uint16_t code)
{
	auth_code  = code;
	authorized = 0;
}

void legacy_reset_auth()
{
	authorized = 0;
}

/* One fixed buffer for the message coming in, over Bluetooth or USB. The packets
 * are always full, so the last one may reach past the end of the message. */
#define RX_MAX_LEN (LEGACY_HEADER_SIZE + LED_ROWS * LEGACY_MAX_CHUNKS)
#define RX_BUF_LEN ((RX_MAX_LEN + MAX_PACKET_SIZE + 3) / 4 * 4)

static uint32_t rx_buf[RX_BUF_LEN / 4];
static uint16_t rx_len, rx_total; // received, and expected once that is known
static enum { RX_NONE, RX_BLE, RX_USB } rx_from;

/* Adds a packet to the message. Returns 1 when the message is complete, 0 when
 * there is more to come and a negative value when the packet is rejected. */
static int rx_add(int from, uint8_t *val, uint16_t len)
{
	data_legacy_t *d = (data_legacy_t *)rx_buf;

	if (len >= 5 && !memcmp(val, "wang", 5)) {
		// a new message, whatever came before was cut off
		rx_from = from;
		rx_len = 0;
		rx_total = 0;
	} else if (rx_from != from) {
		return -2; // not the start of a message
	}

	if (rx_len + len > sizeof(rx_buf)) {
		rx_from = RX_NONE;
		return -3;
	}
	memcpy((uint8_t *)rx_buf + rx_len, val, len);
	rx_len += len;

	if (!rx_total && rx_len >= offsetof(data_legacy_t, pad6)) {
		uint32_t chunks = bigendian16_sum(d->sizes, 8);
		if (chunks > LEGACY_MAX_CHUNKS) {
			rx_from = RX_NONE;
			return -3; // does not fit into RAM
		}
		rx_total = LEGACY_HEADER_SIZE + LED_ROWS * chunks;
	}
	if (!rx_total || rx_len < rx_total)
		return 0;

	rx_from = RX_NONE; // the next packet has to start a new message
	return 1;
}

int legacy_ble_rx(uint8_t *val, uint16_t len)
{
	_TRACE();

	if (len != LEGACY_TRANSFER_WIDTH) {
		char buf[32];
		int blen = snprintf(buf, sizeof(buf), "BLE: width mismatch %d\n", len);
		cdc_tx_poll((uint8_t *)buf, blen, 10);
		return -1;
	}

	if (badge_cfg.ble_security && !authorized) {
		if (!memcmp(val, "wang", 4)) {
			char buf[32];
			int blen = snprintf(buf, sizeof(buf), "BLE: rejected - not authed\n");
			cdc_tx_poll((uint8_t *)buf, blen, 10);
			return -4;
		}

		if (len >= 4
			&& val[0] >= '0' && val[0] <= '9'
			&& val[1] >= '0' && val[1] <= '9'
			&& val[2] >= '0' && val[2] <= '9'
			&& val[3] >= '0' && val[3] <= '9')
		{
			uint16_t attempt = (val[0] - '0') * 1000
			                 + (val[1] - '0') * 100
			                 + (val[2] - '0') * 10
			                 + (val[3] - '0');

			if (attempt == auth_code) {
				authorized = 1;
				char buf[32];
				int blen = snprintf(buf, sizeof(buf), "BLE: auth OK\n");
				cdc_tx_poll((uint8_t *)buf, blen, 10);
				return 0;
			} else {
				char buf[48];
				int blen = snprintf(buf, sizeof(buf), "BLE: wrong code got=%04d exp=%04d\n", attempt, auth_code);
				cdc_tx_poll((uint8_t *)buf, blen, 10);
				return -5;
			}
		}

		char buf[32];
		int blen = snprintf(buf, sizeof(buf), "BLE: invalid code attempt\n");
		cdc_tx_poll((uint8_t *)buf, blen, 10);
		return -5;
	}

	int ret = rx_add(RX_BLE, val, len);

	// log transfer progress over CDC
	char buf[48];
	int blen = snprintf(buf, sizeof(buf), "BLE: rx %d of %d, result %d\n",
				rx_len, rx_total, ret);
	cdc_tx_poll((uint8_t *)buf, blen, 10);

	if (ret < 0)
		return ret;
	if (ret > 0) {
		data_legacy_t *d = (data_legacy_t *)rx_buf;
		clock_sync(d->timestamp[3], d->timestamp[4], d->timestamp[5]);
		data_flatSave((uint8_t *)rx_buf, rx_total);
		handle_after_rx();
	}
	return 0;
}

int legacy_usb_rx(uint8_t *buf, uint16_t len)
{
	PRINT("dump first 8 bytes: %02x %02x %02x %02x %02x %02x %02x %02x\n",
				buf[0], buf[1], buf[2], buf[3],
				buf[4], buf[5], buf[6], buf[7]);

	int ret = rx_add(RX_USB, buf, len);
	if (ret < 0)
		return ret;
	if (ret > 0) {
		data_flatSave((uint8_t *)rx_buf, rx_total);
		handle_after_rx();
	}
	return 0;
}

void legacy_bypass_auth()
{
    authorized = 1;   // skip auth entirely if KEY4 is pressed
}