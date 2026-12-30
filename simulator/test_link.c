// Exercise the firmware GAP callbacks using synthetic WCH events.
#include <assert.h>
#include "../src/ble/peripheral.c"

static int enrolling, requests, rejected;
int security_window(void) { return enrolling; }
void bonds_connected(uint16_t h) { assert(h == 7); }
void bonds_disconnected(uint8_t reason) { assert(reason == 8); }
void legacy_disconnect(void) {}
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
    enrolling = 1;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    assert(requests == 1 && conn_list.connHandle == 7);
    e.linkCmpl.connectionHandle = 9;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    gap_onParamUpdate(9, 12, 0, 100);
    assert(rejected == 1 && requests == 1 && conn_list.connHandle == 7);
    gapRoleEvent_t lost = {0};
    lost.linkTerminate.opcode = GAP_LINK_TERMINATED_EVENT;
    lost.linkTerminate.connectionHandle = 7;
    lost.linkTerminate.reason = 8;
    gap_onStateChange(GAPROLE_WAITING, &lost);
    gap_onParamUpdate(7, 12, 0, 600);
    assert(conn_list.connHandle == GAP_CONNHANDLE_INIT);
    e.linkCmpl.connectionHandle = 7;
    enrolling = 0;
    gap_onStateChange(GAPROLE_CONNECTED, &e);
    assert(requests == 1);
    puts("Enrollment, rejected link, stale update and normal connection passed");
}
