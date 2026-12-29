#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "ISP583.h"

#include "data.h"
#include "security.h"
#include "leddrv.h"

uint32_t bigendian16_sum(uint16_t *s, int len)
{
	uint32_t sum = 0;
	while (len-- > 0) {
		sum += bswap16(s[len]);
	}
	return sum;
}

uint32_t data_flatSave(uint8_t *data, uint32_t len)
{
	if (len > BOND_START) return 1;
	uint32_t r = EEPROM_ERASE(0, len);
	if (r) 
		return r;
	return EEPROM_WRITE(0, data, len);
}

void data_get_header(data_legacy_t *buf)
{
	EEPROM_READ(0, buf, LEGACY_HEADER_SIZE);
}

static void __chunk2buffer(uint16_t *bm, uint8_t *chunk, int col) 
{
	uint16_t tmpbm[8] = {0};
	for (int i=0; i<8; i++) {
		for (int j=0; j<11; j++) {
			tmpbm[i] |= ((chunk[j] >> (7-i)) & 0x01) << j;
		}
	}
	for (int i=0; i<8; i++) {
		bm[col+i] = tmpbm[i];
	}
}

bm_t *flash2newbm(uint32_t n)
{
	data_legacy_t header;
	data_get_header(&header);
	if (memcmp(header.header, "wang", 5))
		return NULL;

	uint32_t chunks = bswap16(header.sizes[n]);
	if (chunks > LEGACY_MAX_CHUNKS)
		return NULL;

	bm_t *bm = bm_new(chunks * 8);
	if (!bm)
		return NULL;

	uint32_t offs = LEGACY_HEADER_SIZE
		+ bigendian16_sum(header.sizes, n) * LED_ROWS;

	// 8 chunks at a time, EEPROM_READ needs a buffer aligned to 4 bytes
	uint32_t raw[8 * LED_ROWS / 4];
	for (uint32_t i = 0; i < chunks; i++) {
		if (i % 8 == 0) {
			uint32_t left = chunks - i;
			EEPROM_READ(offs + i * LED_ROWS, raw,
					(left > 8 ? 8 : left) * LED_ROWS);
		}
		__chunk2buffer(bm->buf, (uint8_t *)raw + i % 8 * LED_ROWS, i * 8);
	}

	bm->is_flash = (header.flash & (1 << n)) != 0;
	bm->is_marquee = (header.marquee & (1 << n)) != 0;
	bm->modes = header.modes[n];

	return bm;
}

uint16_t data_read_highscore(void)
{
    uint16_t magic, hs;
    EEPROM_READ(HIGHSCORE_EEPROM_OFFSET, &magic, sizeof(magic));
    EEPROM_READ(HIGHSCORE_EEPROM_OFFSET + 2, &hs, sizeof(hs));
    if (magic != HIGHSCORE_MAGIC)
        return 0;
    return hs;
}

void data_write_highscore(uint16_t score)
{
    uint16_t buf[2];
    buf[0] = HIGHSCORE_MAGIC;
    buf[1] = score;
    EEPROM_ERASE(HIGHSCORE_EEPROM_OFFSET, sizeof(buf));
    EEPROM_WRITE(HIGHSCORE_EEPROM_OFFSET, buf, sizeof(buf));
}
