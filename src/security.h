#ifndef BADGE_SECURITY_H
#define BADGE_SECURITY_H
#include <stdint.h>

enum { PIN_DISABLED, PIN_DYNAMIC, PIN_STATIC, PIN_REGENERATE };
int pin_authorized(void);
void pin_disconnect(void);
uint16_t pin_pairing(void);
int pin_authenticate(const uint8_t *digits);
int pin_configure(uint8_t mode);
void pin_allow_setup(void);
int pin_write(const uint8_t *value, uint16_t len);
void pin_display_result(void);
#endif
