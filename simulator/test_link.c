// Exercise the firmware GAP callbacks using synthetic WCH events.
#include <assert.h>
#include "../src/ble/peripheral.c"

static int requests, rejected, stream_stops;
badge_cfg_t badge_cfg;
void bonds_connected(uint16_t h) { assert(h == 7); }
void bonds_disconnected(uint8_t reason) { assert(reason == 8); }
void legacy_disconnect(void) {}
void stream_stop(void) { ++stream_stops; }
bStatus_t GAPRole_SetParameter(uint16_t param, uint16_t len, void *value) { return SUCCESS; }
bStatus_t GAPRole_TerminateLink(uint16_t h)
{
    assert(h == 9);
    ++rejected;
    return SUCCESS;
}
bStatus_t GAPRole_PeripheralConnParamUpdateReq(uint16_t h, uint16_t min, uint16_t max,
                                             uint16_t latency, uint16_t timeout, uint8_t task)
{
    assert(h == 7 && min == 12 && max == 24 && latency == 0 && timeout == 600);
    ++requests;
    return SUCCESS;
}
int main(void)
{
    initConn(&conn_list);
    gapRoleEvent_t e = {0};
    e.linkCmpl.opcode = GAP_LINK_ESTABLISHED_EVENT;
    e.linkCmpl.connectionHandle = 7;
    e.linkCmpl.connTimeout = 100;
    badge_cfg.ble_security = SECURITY_PAIRED;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    assert(requests == 1 && conn_list.connHandle == 7);
    e.linkCmpl.connectionHandle = 9;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    gap_onParamUpdate(9, 12, 0, 100);
    assert(rejected == 1 && requests == 1 && conn_list.connHandle == 7);
    gapRoleEvent_t lost = {0};
    lost.linkTerminate.opcode = GAP_LINK_TERMINATED_EVENT;
    lost.linkTerminate.reason = 8;
    lost.linkTerminate.connectionHandle = 9;
    gap_onStateChange(GAPROLE_WAITING, &lost);
    assert(stream_stops == 0 && conn_list.connHandle == 7);
    lost.linkTerminate.connectionHandle = 7;
    gap_onStateChange(GAPROLE_WAITING, &lost);
    assert(stream_stops == 1);
    gap_onParamUpdate(7, 12, 0, 600);
    assert(conn_list.connHandle == GAP_CONNHANDLE_INIT);
    e.linkCmpl.connectionHandle = 7;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    assert(requests == 2);
    gap_onStateChange(GAPROLE_WAITING, &lost);
    e.linkCmpl.connTimeout = 600;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    assert(requests == 2);
    gap_onStateChange(GAPROLE_WAITING, &lost);
    e.linkCmpl.connTimeout = 100;
    badge_cfg.ble_security = SECURITY_DISABLED;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    assert(requests == 2);
    puts("Protected reconnect, rejected link, stale update and open connection passed");
}
