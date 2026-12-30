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
enum { TMR0_IRQn, GPIO_A_IRQn, GPIO_B_IRQn, TMR3_IRQn, BLEB_IRQn, BLEL_IRQn };
typedef struct { uint8_t IPRIOR[6]; } PFIC_Type;
extern PFIC_Type sim_pfic;
#define PFIC (&sim_pfic)
#define PFIC_SetPriority(irq, priority) (PFIC->IPRIOR[irq] = (priority))
#define read_csr(reg) ((reg) == 0x804 ? 3u : 0u) // startup_CH583.S

extern uint32_t enabled_irqs;
#define SetSysClock(source) NOTHING
#define PFIC_EnableIRQ(irq) (enabled_irqs |= 1u << (irq))
#define PFIC_DisableAllIRQ() NOTHING
#define SYS_DisableAllIrq(before) (*(before) = enabled_irqs, enabled_irqs = 0)

typedef enum { GPIO_ModeIN_Floating, GPIO_ModeIN_PU, GPIO_ModeIN_PD } GPIOModeTypeDef;
enum { GPIO_ITMode_FallEdge, GPIO_ITMode_RiseEdge };
// GPIO banks accessed directly by the LED driver.
extern uint32_t sim_gpio[2][6];
#define BA_PA ((volatile uint8_t *)sim_gpio[0])
#define BA_PB ((volatile uint8_t *)sim_gpio[1])
#define GPIO_DIR 0x00
#define GPIO_OUT 0x08
#define GPIO_PD_DRV 0x14
#define GPIO_Pin_All (0xFFFFFFFFu)
#define GPIO_Pin_0 (1u << 0)
#define GPIO_Pin_1 (1u << 1)
#define GPIO_Pin_2 (1u << 2)
#define GPIO_Pin_3 (1u << 3)
#define GPIO_Pin_4 (1u << 4)
#define GPIO_Pin_5 (1u << 5)
#define GPIO_Pin_6 (1u << 6)
#define GPIO_Pin_7 (1u << 7)
#define GPIO_Pin_8 (1u << 8)
#define GPIO_Pin_9 (1u << 9)
#define GPIO_Pin_10 (1u << 10)
#define GPIO_Pin_11 (1u << 11)
#define GPIO_Pin_12 (1u << 12)
#define GPIO_Pin_13 (1u << 13)
#define GPIO_Pin_14 (1u << 14)
#define GPIO_Pin_15 (1u << 15)
#define GPIO_Pin_16 (1u << 16)
#define GPIO_Pin_17 (1u << 17)
#define GPIO_Pin_18 (1u << 18)
#define GPIO_Pin_19 (1u << 19)
#define GPIO_Pin_20 (1u << 20)
#define GPIO_Pin_21 (1u << 21)
#define GPIO_Pin_22 (1u << 22)
#define GPIO_Pin_23 (1u << 23)
void set_pins(int port, uint32_t pins, int pin_mode);
uint32_t read_pins(int port);
#define GPIOA_ModeCfg(pins, pin_mode) set_pins(0, pins, pin_mode)
#define GPIOB_ModeCfg(pins, pin_mode) set_pins(1, pins, pin_mode)
#define GPIOA_ReadPort() read_pins(0)
#define GPIOB_ReadPort() read_pins(1)
#define GPIOA_ReadPortPin(pin) (read_pins(0) & (pin))
#define GPIOB_ReadPortPin(pin) (read_pins(1) & (pin))

/* Interrupts of the pins, they are what wakes the badge up */
void set_interrupt(int port, uint32_t pins, int edge);
extern uint16_t R16_PA_INT_EN, R16_PB_INT_EN, R16_PB_INT_IF, pin_remap;
#define GPIOA_ITModeCfg(pins, edge) set_interrupt(0, pins, edge)
#define GPIOB_ITModeCfg(pins, edge) set_interrupt(1, pins, edge)
#define GPIOA_ClearITFlagBit(pins) NOTHING
#define RB_PIN_INTX 1
#define GPIOPinRemap(state, function) (pin_remap |= (function))

/* Power and reset */
enum { RB_SLP_GPIO_WAKE = 0x10, Long_Delay = 0, RB_RESET_FLAG = 7, RB_SOFTWARE_RESET = 1 };
extern uint8_t wakeup_sources, R8_RST_WDOG_CTRL;
extern uint16_t R16_INT32K_TUNE;
#define PWR_PeriphWakeUpCfg(state, sources, delay) (wakeup_sources |= (sources))
void LowPower_Shutdown(uint8_t keep);
uint8_t reset_status(void);
#define R8_RESET_STATUS reset_status()
#define FLASH_ROM_SW_RESET() NOTHING
#define sys_safe_access_enable() NOTHING
void sys_safe_access_disable(void);

/* Battery */
#define Calibration_LSI(level) NOTHING
#define ADC_ExtSingleChSampInit(frequency, gain) NOTHING
#define ADC_DataCalib_Rough() 0
#define ADC_ChannelCfg(channel) NOTHING
#define ADC_ExcutSingleConver() 2800 // 4.05 V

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
uint32_t rtc_count(void);
#define R32_RTC_CNT_DAY (rtc_count() / 86400)
#define R16_RTC_CNT_2S (rtc_count() % 86400 / 2)
