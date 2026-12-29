#pragma once
#include <stdint.h>

enum { SECURITY_DISABLED, SECURITY_PAIRED };
#define BOND_START 0x6000u
#define BOND_PAGES 4u
int security_authorized(void);
int security_select(uint8_t mode);
int security_forget(void);
int security_enroll(void);
int security_window(void);
unsigned security_seconds(void);
void security_close(void);
void security_poll(void);
void security_display(uint32_t passkey);
void security_message(const char *text);

// Radio adapter. The simulator supplies a fake link instead of the WCH stack.
const char *radio_error(void);
int radio_connected(void);
int radio_count(void);
int radio_trusted(void);
int radio_pairable(int enable);
int radio_forget(void);
void radio_disconnect(void);
