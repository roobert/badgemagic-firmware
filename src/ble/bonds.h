#pragma once
#include "CH58xBLE_LIB.h"

extern gapBondCBs_t bond_managers;
void bonds_storage(bleConfig_t *cfg);
void bonds_init(void);
void bonds_connected(uint16_t handle);
void bonds_disconnected(uint8_t reason);
