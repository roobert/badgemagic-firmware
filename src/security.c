#include "CH58xBLE_LIB.h"
#include "config.h"
#include "security.h"

// One peripheral connection on this board. Never persist authentication or a dynamic PIN.
static uint8_t unlocked, failures, setup_allowed;
static uint16_t dynamic_pin = UINT16_MAX;
static uint32_t blocked_at, setup_at;

int pin_authorized(void)
{
    return badge_cfg.ble_security == PIN_DISABLED || unlocked;
}

void pin_disconnect(void)
{
    unlocked = 0;
    setup_allowed = 0;
}

static uint16_t generate(uint16_t previous)
{
    uint16_t pin = tmos_rand() % 10000;
    return pin == previous ? (pin + 1) % 10000 : pin;
}

uint16_t pin_pairing(void)
{
    if (badge_cfg.ble_security == PIN_STATIC)
        return badge_cfg.static_pin;
    unlocked = 0;
    dynamic_pin = generate(dynamic_pin);
    return dynamic_pin;
}

int pin_authenticate(const uint8_t *digits)
{
    if (!badge_cfg.ble_security)
        return -1;
    // TMOS ticks are 625 us. Reconnecting does not reset the cooldown.
    uint32_t now = TMOS_GetSystemClock();
    if (failures >= 5) {
        if ((uint32_t)(now - blocked_at) < 30 * 1600)
            return -1;
        failures = 0;
    }
    uint16_t attempt = 0;
    for (int i = 0; i < 4; i++) {
        if (digits[i] < '0' || digits[i] > '9')
            return -1;
        attempt = attempt * 10 + digits[i] - '0';
    }
    uint16_t expected = badge_cfg.ble_security == PIN_STATIC ? badge_cfg.static_pin : dynamic_pin;
    if (attempt != expected) {
        if (++failures == 5)
            blocked_at = now;
        return -1;
    }
    failures = 0;
    unlocked = 1;
    return 0;
}

void pin_allow_setup(void)
{
    setup_allowed = 1;
    setup_at = TMOS_GetSystemClock();
}

int pin_configure(uint8_t mode)
{
    uint8_t old_mode = badge_cfg.ble_security;
    uint16_t old_pin = badge_cfg.static_pin;
    if (mode > PIN_REGENERATE || (mode == PIN_REGENERATE && old_mode != PIN_STATIC))
        return -1;
    if (mode == old_mode)
        return 0;
    badge_cfg.ble_security = mode == PIN_REGENERATE ? PIN_STATIC : mode;
    badge_cfg.static_pin = badge_cfg.ble_security == PIN_STATIC ? generate(old_pin) : UINT16_MAX;
    if (cfg_writeflash_def(&badge_cfg)) {
        badge_cfg.ble_security = old_mode;
        badge_cfg.static_pin = old_pin;
        return -1;
    }
    dynamic_pin = UINT16_MAX;
    failures = 0;
    pin_disconnect();
    return 0;
}

// F058 accepts a four-digit credential or a single mode command. It never returns a PIN.
int pin_write(const uint8_t *value, uint16_t len)
{
    if (len == 4)
        return pin_authenticate(value);
    if (len != 1 || !pin_authorized() || *value == badge_cfg.ble_security)
        return -1;
    if (!badge_cfg.ble_security) {
        if (!setup_allowed)
            return -1;
        setup_allowed = 0;
        if ((uint32_t)(TMOS_GetSystemClock() - setup_at) >= 30 * 1600)
            return -1;
    }
    if (pin_configure(*value))
        return -1;
    pin_display_result();
    return 0;
}
