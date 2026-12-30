#include "bonds.h"
#include <string.h>
#include "provider.h"
#include "ISP583.h"
#include "../security.h"
#include "../config.h"

static uint16_t connection = GAP_CONNHANDLE_INIT;
static uint8_t configured, revoked, issued, saved, pairing;
static const char *setup_failure = "BT INIT";

const char *radio_error(void) { return setup_failure; }
int radio_connected(void) { return connection != GAP_CONNHANDLE_INIT; }
int radio_count(void)
{
    uint8_t count = 0;
    return GAPBondMgr_GetParameter(GAPBOND_BOND_COUNT, &count) == SUCCESS ? count : -1;
}

// The WCH callbacks receive EEPROM byte addresses and 32-bit word counts.
#define BOND_END (BOND_START + BOND_PAGES * EEPROM_PAGE_SIZE)
_Static_assert(BOND_START % EEPROM_PAGE_SIZE == 0 && BOND_END <= 0x7000, "bond area overlaps metadata");

static uint32_t bond_read(uint32_t addr, uint32_t words, uint32_t *data)
{
    if (addr < BOND_START || addr >= BOND_END || words > (BOND_END - addr) / 4)
        return 1;
    return EEPROM_READ(addr, data, words * 4);
}

static uint32_t bond_write(uint32_t addr, uint32_t words, uint32_t *data)
{
    if (addr < BOND_START || addr >= BOND_END || words > (BOND_END - addr) / 4 ||
        addr % EEPROM_PAGE_SIZE || !words)
        return 1;
#ifdef BADGE_SC
    if ((pairing || issued) && (!issued || !sc_verified() || revoked)) return 1;
#endif
    if (EEPROM_ERASE(addr, words * 4))
        return 1;
    return EEPROM_WRITE(addr, data, words * 4);
}

void bonds_storage(bleConfig_t *cfg)
{
    cfg->SNVAddr = BOND_START;
    cfg->SNVBlock = EEPROM_PAGE_SIZE;
    cfg->SNVNum = BOND_PAGES;
    cfg->readFlashCB = bond_read;
    cfg->writeFlashCB = bond_write;
}

void bonds_connected(uint16_t handle)
{
    connection = handle;
#ifdef BADGE_SC
    sc_reset_link();
#endif
    revoked = pairing = issued = saved = 0;
}

// Keep the stack's hex status visible after a failed attempt. No key material.
static void report_error(char *label, uint8_t code)
{
    static const char digits[] = "0123456789ABCDEF";
    label[5] = digits[code >> 4];
    label[6] = digits[code & 15];
    security_message(label);
}

void bonds_disconnected(uint8_t reason)
{
    connection = GAP_CONNHANDLE_INIT;
    if (security_window()) {
        security_close();
        char label[8];
        memcpy(label, pairing || issued ? "LINK 00" : "DROP 00", sizeof(label));
        report_error(label, reason);
    }
    pairing = issued = saved = 0;
}

static bStatus_t bond_option(uint16_t option, uint8_t value)
{
    return GAPBondMgr_SetParameter(option, sizeof(value), &value);
}

int radio_pairable(int enable)
{
    if (enable && (!configured || connection != GAP_CONNHANDLE_INIT))
        return -1;
#ifdef BADGE_SC
    if (enable && sc_prepare()) return -1;
#endif
    // PAIR NEW is physical consent to request security on connection. A host
    // may otherwise report insufficient encryption without initiating pairing.
    int result = bond_option(GAPBOND_PERI_PAIRING_MODE,
                             enable ? GAPBOND_PAIRING_MODE_INITIATE : GAPBOND_PAIRING_MODE_NO_PAIRING);
#ifdef BADGE_SC
    if (!enable || result) sc_cancel();
#endif
    return result;
}

int radio_trusted(void)
{
    uint16_t h = connection;
    return configured && !revoked && !pairing && !issued && h != GAP_CONNHANDLE_INIT &&
           linkDB_State(h, LINK_ENCRYPTED) && linkDB_State(h, LINK_AUTHENTICATED) &&
           (saved || linkDB_State(h, LINK_BOUND));
}

void radio_disconnect(void)
{
    revoked = 1;
    if (connection != GAP_CONNHANDLE_INIT)
        GAPRole_TerminateLink(connection);
}

int radio_forget(void)
{
    return GAPBondMgr_SetParameter(GAPBOND_ERASE_ALLBONDS, 0, NULL);
}

static void passcode(uint8_t *addr, uint16_t handle, uint8_t inputs, uint8_t outputs)
{
    if (!configured || revoked || handle != connection || !security_window() || issued || inputs || !outputs) {
        GAPBondMgr_PasscodeRsp(handle, FAILURE, 0);
        return;
    }
    issued = 1;
    uint32_t key = 0;
#ifdef BADGE_SC
    if (sc_passkey(&key)) {
        GAPBondMgr_PasscodeRsp(handle, FAILURE, 0);
        radio_disconnect();
        return;
    }
#else
    radio_disconnect();
    return;
#endif
    security_display(key);
    bStatus_t result = GAPBondMgr_PasscodeRsp(handle, SUCCESS, key);
    if (result != SUCCESS) {
        security_close();
        radio_disconnect();
        char label[] = "CODE 00";
        report_error(label, result);
    }
}

static void pair_state(uint16_t handle, uint8_t state, uint8_t status)
{
    if (revoked || handle != connection || badge_cfg.ble_security != SECURITY_PAIRED)
        return;
    if (state == GAPBOND_PAIRING_STATE_STARTED) {
        pairing = 1;
        if (!security_window()) {
            radio_disconnect();
            return;
        }
    }
#ifdef BADGE_SC
    int completed = state == GAPBOND_PAIRING_STATE_COMPLETE ||
                    state == GAPBOND_PAIRING_STATE_BOND_SAVED ||
                    state == GAPBOND_PAIRING_STATE_BONDED;
    if (status == SUCCESS && (pairing || issued) && completed &&
        (!issued || !sc_verified() || !security_window())) {
        security_close();
        radio_disconnect();
        security_message("SC REQUIRED");
        return;
    }
#endif
    if (status != SUCCESS) {
        radio_disconnect();
        if (security_window()) {
            security_close();
            char label[] = "PAIR 00";
            report_error(label, status);
        }
        return;
    }
    if (state == GAPBOND_PAIRING_STATE_BONDED || state == GAPBOND_PAIRING_STATE_BOND_SAVED) {
        if (issued && !security_window()) {
            radio_disconnect();
            return;
        }
        saved = 1;
        if (security_window()) {
            security_close();
            security_message("PAIRED");
        }
        pairing = issued = 0;
    }
}

gapBondCBs_t bond_managers = {
    .passcodeCB = passcode,
    .pairStateCB = pair_state,
};

void bonds_init(void)
{
    configured = 0;
    setup_failure = "BT CONFIG";
    if (radio_pairable(0)) return;
#ifdef BADGE_SC
    int result = sc_init();
    if (result) {
        setup_failure = result == -1 ? "FLASH USB" : "FLASH ERR";
        return;
    }
    configured =
        !bond_option(GAPBOND_PERI_MITM_PROTECTION, TRUE) &&
        !bond_option(GAPBOND_PERI_IO_CAPABILITIES, GAPBOND_IO_CAP_DISPLAY_ONLY) &&
        !bond_option(GAPBOND_PERI_BONDING_ENABLED, TRUE) &&
        !bond_option(GAPBOND_ERASE_AUTO, FALSE) &&
        !bond_option(GAPBOND_PERI_SC_PROTECTION, TRUE);
    if (configured) setup_failure = NULL;
#else
    setup_failure = "NO SC BUILD";
#endif
}
