#include <CH58x_common.h>

#include "power.h"
#include "button.h"
#include "debug.h"

/* The ROM looks at the BOOT pin (KEY2) only after a reset of the power-on kind, so
 * hold KEY2 while calling this. Same sequence as in HardFault_Handler(). */
__HIGH_CODE
void reset_to_bootloader(void)
{
	PFIC_DisableAllIRQ();
	FLASH_ROM_SW_RESET();
	sys_safe_access_enable();
	R16_INT32K_TUNE = 0xFFFF;
	sys_safe_access_enable();
	R8_RST_WDOG_CTRL |= RB_SOFTWARE_RESET;
	sys_safe_access_disable();
	while (1);
}

// Wake-up edge. Without a real handler the weak stub in the startup code is an
// endless loop: display dark, keys dead, until the battery is empty (#207)
__INTERRUPT
__HIGH_CODE
void GPIOA_IRQHandler(void)
{
	GPIOA_ClearITFlagBit(0xFFFF);
}

__INTERRUPT
__HIGH_CODE
void GPIOB_IRQHandler(void)
{
	R16_PB_INT_IF = 0xFFFF;
}

// What the last reset was, see RB_RESET_FLAG
uint8_t reset_reason(void)
{
	return R8_RESET_STATUS & RB_RESET_FLAG;
}

/* The RTC is the only thing that goes on while the badge is off. It starts at 0 in
 * poweroff() and is not set again until the Bluetooth stack starts. */
uint32_t off_seconds(void)
{
	return (R32_RTC_CNT_DAY & 0x3FFF) * 86400 + R16_RTC_CNT_2S * 2;
}

#define BATTERY_PIN (GPIO_Pin_5) // PA, in the middle of a voltage divider
#define USB_PINS (GPIO_Pin_10 | GPIO_Pin_11) // PB

void poweroff(bool again)
{
	// Any interrupt would end the sleep before it has begun, and the timers would
	// switch pins back on
	uint32_t irqs;
	SYS_DisableAllIrq(&irqs);

	if (!again)
		RTC_InitTime(2020, 1, 1, 0, 0, 0);

	// No pin may float. The LEDs work like little solar cells, and PB8 is one of
	// their pins and shares its interrupt with KEY2. RST# is among these pins too
	GPIOA_ModeCfg(GPIO_Pin_All & ~BATTERY_PIN, GPIO_ModeIN_PU);
	GPIOA_ModeCfg(BATTERY_PIN, GPIO_ModeIN_Floating);
	GPIOB_ModeCfg(GPIO_Pin_All & ~USB_PINS, GPIO_ModeIN_PU);
	GPIOB_ModeCfg(USB_PINS, GPIO_ModeIN_Floating);

	// Configure wake-up, only the keys can do that. The badge starts if one of them is
	// held, see wait_for_switch_on()
	R16_PA_INT_EN = 0;
	R16_PB_INT_EN = 0;
	GPIOPinRemap(ENABLE, RB_PIN_INTX); // interrupt of PB22 instead of PB8
	btn_key1_wakeup(); // also waits until all levels are stable
	// On release: this is the BOOT pin too, low during a reset it could lead into
	// the bootloader
	GPIOB_ITModeCfg(KEY2_PIN, GPIO_ITMode_RiseEdge);
	PFIC_EnableIRQ(GPIO_B_IRQn);
	// The charging status changes whenever the charger likes, on boards with USB-C it
	// is known for that (#117). So it only helps out as long as KEY1 is not known
	if (!btn_key1_known())
		GPIOA_ITModeCfg(CHARGE_STT_PIN, GPIO_ITMode_FallEdge);
	PFIC_EnableIRQ(GPIO_A_IRQn);
	PWR_PeriphWakeUpCfg(ENABLE, RB_SLP_GPIO_WAKE, Long_Delay);

	/* Good bye */
	LowPower_Shutdown(0);
}

void power_init()
{
	Calibration_LSI(Level_128);
	GPIOA_ModeCfg(GPIO_Pin_5, GPIO_ModeIN_Floating);
	ADC_ExtSingleChSampInit(SampleFreq_3_2, ADC_PGA_0);

	int16_t adc_calib = ADC_DataCalib_Rough();
	PRINT("RoughCalib_Value = %d \n", adc_calib);

	ADC_ChannelCfg(1);
}

int batt_raw()
{
	int ret = 0;

	PRINT("ADC reading: \n");
	uint16_t buf[20];
	for(int i = 0; i < 20; i++) {
		uint16_t adc = ADC_ExcutSingleConver();
		ret += adc;
		PRINT("%d \n", adc);
	}

	return ret / 20;
}

int charging_status()
{
	GPIOA_ModeCfg(CHARGE_STT_PIN, GPIO_ModeIN_PU);
	return GPIOA_ReadPortPin(CHARGE_STT_PIN) == 0;
}

#define ZERO_PERCENT_THRES      (3.3)
#define _100_PERCENT_THRES      (4.2)
#define ADC_MAX_VAL             (4096.0) // 12 bit
#define ADC_MAX_VOLT            (2.1)   // Volt
#define R1                      (182.0) // kOhm
#define R2                      (100.0) // kOhm
#define PERCENT_RANGE           (_100_PERCENT_THRES - ZERO_PERCENT_THRES)
#define VOLT_DIV(v)             ((v) / (R1 + R2) * R2) // Voltage divider
#define VOLT_DIV_INV(v)         ((v) / R2 * (R1 + R2)) // .. Inverse
#define ADC2VOLT(raw)           ((raw) / ADC_MAX_VAL * ADC_MAX_VOLT)
#define VOLT2ADC(volt)          ((volt) / ADC_MAX_VOLT * ADC_MAX_VAL)

int batt_raw2percent(int r)
{
	float vadc = ADC2VOLT(r);
	float vbat = VOLT_DIV_INV(vadc);
	float strip = vbat - ZERO_PERCENT_THRES;
	if (strip < PERCENT_RANGE) {
		// Negative values meaning the battery is not connected or died
		return (int)(strip / PERCENT_RANGE * 100.0);
	}
	return 100;
}
