#pragma once

#include <stdint.h>

#define EEPROM_MAX_SIZE (0x8000)
#define EEPROM_PAGE_SIZE (256)
int flash_read(uint32_t at, void *to, uint32_t len);
int flash_write(uint32_t at, const void *from, uint32_t len);
int flash_erase(uint32_t at, uint32_t len);
#define EEPROM_READ(at, to, len) flash_read(at, to, len)
#define EEPROM_WRITE(at, from, len) flash_write(at, from, len)
#define EEPROM_ERASE(at, len) flash_erase(at, len)
