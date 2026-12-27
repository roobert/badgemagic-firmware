/* What the firmware uses of the chip library. Things that do not matter on a PC do
 * nothing, the rest is in hardware.c. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define __INTERRUPT
#define __HIGH_CODE
#define FREQ_SYS 60000000
#define MAX_PACKET_SIZE 64
#define min(a, b) ((a) < (b) ? (a) : (b))
#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif

#define NOTHING do {} while (0)
#define ENABLE 1
enum { CLK_SOURCE_PLL_60MHz };
enum { TMR0_IRQn, TMR3_IRQn };
#define SetSysClock(source) NOTHING
#define PFIC_EnableIRQ(irq) NOTHING

typedef enum { GPIO_ModeIN_Floating, GPIO_ModeIN_PU, GPIO_ModeIN_PD } GPIOModeTypeDef;
enum { GPIO_ITMode_FallEdge, GPIO_ITMode_RiseEdge };
#define GPIO_Pin_1 (1u << 1)
#define GPIO_Pin_2 (1u << 2)
#define GPIO_Pin_3 (1u << 3)
#define GPIO_Pin_6 (1u << 6)
#define GPIO_Pin_7 (1u << 7)
#define GPIO_Pin_8 (1u << 8)
#define GPIO_Pin_9 (1u << 9)
#define GPIO_Pin_13 (1u << 13)
#define GPIO_Pin_14 (1u << 14)
#define GPIO_Pin_16 (1u << 16)
#define GPIO_Pin_17 (1u << 17)
#define GPIO_Pin_22 (1u << 22)
void set_pins(int port, uint32_t pins, int pin_mode);
uint32_t read_pins(int port);
#define GPIOA_ModeCfg(pins, pin_mode) set_pins(0, pins, pin_mode)
#define GPIOB_ModeCfg(pins, pin_mode) set_pins(1, pins, pin_mode)
#define GPIOA_ReadPort() read_pins(0)
#define GPIOB_ReadPort() read_pins(1)
#define GPIOB_ReadPortPin(pin) (read_pins(1) & (pin))
#define GPIOA_ITModeCfg(pins, edge) NOTHING

#define TMR0_3_IT_CYC_END 1
#define TMR0_TimerInit(cycles) NOTHING
#define TMR0_ITCfg(state, flag) NOTHING
#define TMR0_GetITFlag(flag) 1
#define TMR0_ClearITFlag(flag) NOTHING
#define TMR3_TimerInit(cycles) NOTHING
#define TMR3_ITCfg(state, flag) NOTHING
#define TMR3_GetITFlag(flag) 1
#define TMR3_ClearITFlag(flag) NOTHING

void DelayMs(uint16_t ms);
void SYS_ResetExecute(void);
void RTC_GetTime(uint16_t *, uint16_t *, uint16_t *, uint16_t *, uint16_t *, uint16_t *);
void RTC_InitTime(uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t);
