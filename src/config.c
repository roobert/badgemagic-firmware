/**
 * TODO: needs constraints checking as some of the config fields may have
 * invalid values which will make the badge broke.
 */
#include "config.h"
#include "security.h"
#include <stddef.h>
#include "button.h"
#include "resource.h"
#include "res/foss-asia-2.xbm"
#include "debug.h"
#include "util/crc.h"

#include "ISP583.h"
#include <stdlib.h>

#define CFG_SIZE sizeof(badge_cfg_t)
#define CFG_DEF_FLASH_OFFS (EEPROM_MAX_SIZE - CFG_SIZE - 1) // Default offset

badge_cfg_t badge_cfg;

/* In case of first time firmware upgrading */
void cfg_fallback()
{
	badge_cfg.version = CFG_VERSION;
	badge_cfg.reserved = UINT16_MAX;
	badge_cfg.ble_always_on = 1; // unattended display, reachable without the menu
	memcpy(badge_cfg.ble_devname, "LED Badge Magic\0\0\0\0", 20);
	/* OEM app testing: */
	// memcpy(badge_cfg.ble_devname, "LSLED\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 20);

	badge_cfg.led_brightness = 0;
	badge_cfg.led_scan_freq = 2000;

	badge_cfg.splash_speedT = 30; // ms

	int splash_size = ALIGN_1BYTE(splash.w) * splash.h;
	memcpy(badge_cfg.splash_bm_bits, splash.bits, splash_size);
	badge_cfg.splash_bm_w = splash.w;
	badge_cfg.splash_bm_h = splash.h;
	badge_cfg.splash_bm_fh = splash.fh;

	badge_cfg.reset_rx = FALSE;
	badge_cfg.ble_security = 0;  // insecure by default
	badge_cfg.key1_pin = KEY1_UNKNOWN;
	badge_cfg.key1_high = 0;
}

void cfg_update_crc(badge_cfg_t *cfg)
{
	cfg->crc = crc_cal((uint8_t *)cfg, CFG_SIZE - 1);
	PRINT(__func__);
	PRINT(": crc: %02X\n", cfg->crc);
}

int cfg_writeflash(uint16_t flash_offs, badge_cfg_t *cfg)
{
	if (flash_offs + CFG_SIZE > EEPROM_MAX_SIZE) {
		return -1;
	}
	cfg_update_crc(cfg);
	// Data-Flash has to be erased before it can be written again
	uint16_t start = flash_offs & ~(EEPROM_PAGE_SIZE - 1);
	int ret = EEPROM_ERASE(start, EEPROM_MAX_SIZE - start);
	if (ret)
		return ret;
	return EEPROM_WRITE(flash_offs, cfg, CFG_SIZE);
}

int cfg_readflash(uint16_t flash_offs, badge_cfg_t *cfg)
{
	int ret = EEPROM_READ(flash_offs, cfg, CFG_SIZE);
	if (ret)
		return ret;

    if (cfg->version == CFG_VERSION)
        return cfg->ble_security > SECURITY_PAIRED || crc_cal((uint8_t *)cfg, CFG_SIZE);

    // Keep settings and the packed layout, discarding the former credential.
    if (cfg->version == UINT16_MAX && cfg->reserved == UINT16_MAX) {
        size_t prefix = offsetof(badge_cfg_t, ble_always_on);
        if (cfg->ble_security > 1 || crc_cal((uint8_t *)cfg + prefix, CFG_SIZE - prefix))
            return -1;
    } else if (cfg->version != 0xB501 || cfg->ble_security > 2 || crc_cal((uint8_t *)cfg, CFG_SIZE)) {
        return -1;
    }
    cfg->version = CFG_VERSION;
    cfg->reserved = UINT16_MAX;
    cfg->ble_security = cfg->ble_security ? SECURITY_PAIRED : SECURITY_DISABLED;
    return cfg_writeflash(flash_offs, cfg);
}

int cfg_readflash_def(badge_cfg_t *cfg)
{
	return cfg_readflash(CFG_DEF_FLASH_OFFS, cfg);
}

int cfg_writeflash_def(badge_cfg_t *cfg)
{
	return cfg_writeflash(CFG_DEF_FLASH_OFFS, cfg);
}

void cfg_init()
{
	badge_cfg_t cfg;
	int r = cfg_readflash_def(&cfg);
	if (r) {
		cfg_fallback();
        // Only a genuinely blank configuration defaults to open access.
        uint8_t raw[CFG_SIZE];
        if (EEPROM_READ(CFG_DEF_FLASH_OFFS, raw, sizeof(raw)))
            badge_cfg.ble_security = SECURITY_PAIRED;
        else
            for (size_t i = 0; i < sizeof(raw); i++)
                if (raw[i] != 0xff) {
                    badge_cfg.ble_security = SECURITY_PAIRED;
                    break;
                }
		PRINT("configuration falling back: %02x\n", r);
	} else {
		memcpy(&badge_cfg, &cfg, CFG_SIZE);
		PRINT("configuration read from flash successfully\n");
	}
}