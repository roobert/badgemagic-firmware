# Runs the firmware on a PC, see README.md
#
#   make          builds the simulator and runs all tests
#   make random   random messages, key presses and commands, another run with SEED=2

SRC = ../src
BUILD = build
SEED ?= 1
ROUNDS ?= 5000

FIRMWARE = main leddrv animation bmlist button config data flappy font font3x5 game \
	legacyctrl security ble/bonds ble/provider ngctrl offlog pong power resource util xbm util/crc
SIMULATOR = hardware sim tests random live

CFLAGS = -std=gnu17 -g -O1
ifeq ($(shell uname -s),Darwin)
# macOS ucontext declarations and Clang's stricter callback diagnostics.
CFLAGS += -D_XOPEN_SOURCE=700 -D_DARWIN_C_SOURCE -Wno-error=incompatible-function-pointer-types
endif
BLE_LIB_DIR ?= ../CH5xx_ble_firmware_library/BLE
INCLUDES = -Istub -I. -I$(SRC) -I$(BLE_LIB_DIR)
VERSIONS = -DBADGE_SC -DSC_TEST -DHW_KEY_COUNT=2 -DLED_T_PB6=1 -DVERSION='"simulator"' -DVERSION_ABBR='"sim"'
HEADERS = $(wildcard *.h stub/*.h $(SRC)/*.h $(SRC)/ble/*.h)

FIRMWARE_OBJECTS = $(FIRMWARE:%=$(BUILD)/firmware/%.o)
OBJECTS = $(FIRMWARE_OBJECTS) $(BUILD)/sc.o $(SIMULATOR:%=$(BUILD)/%.o)
PROGRAMS = $(BUILD)/sim $(BUILD)/sim-guard

LINK_GC = -Wl,--gc-sections
ifeq ($(shell uname -s),Darwin)
LINK_GC = -Wl,-dead_strip
endif

test: $(PROGRAMS) $(BUILD)/test-link
	$(BUILD)/test-link
	zig test $(SRC)/ble/sc.zig -O ReleaseSafe
	$(BUILD)/sim
	$(BUILD)/sim-guard

$(BUILD)/test-link: test_link.c $(SRC)/ble/peripheral.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INCLUDES) $(VERSIONS) -ffunction-sections -fdata-sections $(LINK_GC) $< -o $@

$(BUILD)/sc.o: $(SRC)/ble/sc.zig Makefile
	@mkdir -p $(@D)
	zig build-obj $< -O ReleaseSmall -femit-bin=$@

random: $(PROGRAMS)
	$(BUILD)/sim random $(ROUNDS) $(SEED)
	$(BUILD)/sim-guard random $(ROUNDS) $(SEED)

# The heap of the badge, and one that finds mistakes
$(BUILD)/sim: $(OBJECTS) $(BUILD)/heap_badge.o
	$(CC) -o $@ $^
$(BUILD)/sim-guard: $(OBJECTS) $(BUILD)/heap_guard.o
	$(CC) -o $@ $^

# The firmware is written for a 32 bit chip, its warnings on a PC say nothing
$(BUILD)/firmware/%.o: $(SRC)/%.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -w -fpermissive $(INCLUDES) $(VERSIONS) -include stub/firmware.h -c -o $@ $<

$(BUILD)/%.o: %.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -fpermissive $(INCLUDES) $(VERSIONS) -c -o $@ $<

clean:
	rm -r $(BUILD)

.PHONY: test random clean

.PHONY: test-live
test-live: $(PROGRAMS)
	python3 test_live.py $(PROGRAMS)
