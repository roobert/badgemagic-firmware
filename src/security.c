#include "CH58xBLE_LIB.h"
#include "config.h"
#include "security.h"

static uint32_t opened;
static int enrolling;

int security_authorized(void)
{
    return badge_cfg.ble_security == SECURITY_DISABLED || radio_trusted();
}

int security_window(void)
{
    // TMOS units are 625 us. A valid connection does not extend enrollment.
    return enrolling && badge_cfg.ble_security == SECURITY_PAIRED &&
           (uint32_t)(TMOS_GetSystemClock() - opened) < 60u * 1600;
}

unsigned security_seconds(void)
{
    uint32_t elapsed = (uint32_t)(TMOS_GetSystemClock() - opened) / 1600;
    return enrolling && elapsed < 60 ? 60 - elapsed : 0;
}

void security_close(void)
{
    enrolling = 0;
    radio_pairable(0);
}

void security_poll(void)
{
    if (enrolling && !security_window()) {
        security_close();
        radio_disconnect();
        security_message("EXPIRED");
    }
}

int security_enroll(void)
{
    if (badge_cfg.ble_security != SECURITY_PAIRED || radio_pairable(1))
        return -1;
    opened = TMOS_GetSystemClock();
    enrolling = 1;
    return 0;
}

int security_forget(void)
{
    security_close();
    radio_disconnect();
    return radio_forget();
}

int security_select(uint8_t mode)
{
    if (mode > SECURITY_PAIRED || (mode == SECURITY_PAIRED && radio_error()))
        return -1;
    uint8_t previous = badge_cfg.ble_security;
    if (previous == mode)
        return 0;
    if (security_forget())
        return -1;
    badge_cfg.ble_security = mode;
    if (cfg_writeflash_def(&badge_cfg)) {
        badge_cfg.ble_security = previous;
        return -1;
    }
    return 0;
}
