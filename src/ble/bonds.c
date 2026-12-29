#include "bonds.h"
#include "ISP583.h"
#include "../security.h"
#include "../config.h"

static uint16_t connection = GAP_CONNHANDLE_INIT;
static uint8_t configured, revoked, issued, saved;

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
    revoked = issued = saved = 0;
}

void bonds_disconnected(void)
{
    connection = GAP_CONNHANDLE_INIT;
    if (issued && security_window()) {
        security_close();
        security_message("CANCELLED");
    }
    issued = saved = 0;
}

static bStatus_t bond_option(uint16_t option, uint8_t value)
{
    return GAPBondMgr_SetParameter(option, sizeof(value), &value);
}

int radio_pairable(int enable)
{
    if (enable && (!configured || connection != GAP_CONNHANDLE_INIT))
        return -1;
    return bond_option(GAPBOND_PERI_PAIRING_MODE,
                       enable ? GAPBOND_PAIRING_MODE_WAIT_FOR_REQ : GAPBOND_PAIRING_MODE_NO_PAIRING);
}

int radio_trusted(void)
{
    uint16_t h = connection;
    return configured && !revoked && !issued && h != GAP_CONNHANDLE_INIT &&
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
    uint32_t key = 1 + tmos_rand() % 999999;
    security_display(key);
    if (GAPBondMgr_PasscodeRsp(handle, SUCCESS, key) != SUCCESS)
        radio_disconnect();
}

static void pair_state(uint16_t handle, uint8_t state, uint8_t status)
{
    if (revoked || handle != connection || badge_cfg.ble_security != SECURITY_PAIRED)
        return;
    if (state == GAPBOND_PAIRING_STATE_STARTED && !security_window()) {
        radio_disconnect();
        return;
    }
    if (status != SUCCESS) {
        radio_disconnect();
        if (security_window()) {
            security_close();
            security_message("FAILED");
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
        issued = 0;
    }
}

gapBondCBs_t bond_managers = {
    .passcodeCB = passcode,
    .pairStateCB = pair_state,
};

void bonds_init(void)
{
    configured = !radio_pairable(0) &&
        !bond_option(GAPBOND_PERI_MITM_PROTECTION, TRUE) &&
        !bond_option(GAPBOND_PERI_IO_CAPABILITIES, GAPBOND_IO_CAP_DISPLAY_ONLY) &&
        !bond_option(GAPBOND_PERI_BONDING_ENABLED, TRUE) &&
        !bond_option(GAPBOND_ERASE_AUTO, FALSE) &&
        !bond_option(GAPBOND_PERI_SC_PROTECTION, TRUE);
}
