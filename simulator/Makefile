# Runs the firmware on a PC, see README.md
#
#   make          builds the simulator and runs all tests
#   make random   random messages, key presses and commands, another run with SEED=2

SRC = ../src
BUILD = build
SEED ?= 1
ROUNDS ?= 5000
B1144C = 1
include ../features.mk

FIRMWARE = main leddrv animation bmlist button config data font font3x5 \
	legacyctrl security ble/bonds ble/provider ngctrl offlog power resource util xbm util/crc
ifeq ($(GAMES),1)
FIRMWARE += game flappy pong
endif
SIMULATOR = hardware sim tests random live

CFLAGS = -std=gnu17 -g -O1 $(FEATURE_FLAGS)
ifeq ($(shell uname -s),Darwin)
# macOS ucontext declarations and Clang's stricter callback diagnostics.
CFLAGS += -D_XOPEN_SOURCE=700 -D_DARWIN_C_SOURCE -Wno-error=incompatible-function-pointer-types
endif
BLE_LIB_DIR ?= ../CH5xx_ble_firmware_library/BLE
INCLUDES = -Istub -I. -I$(SRC) -I$(BLE_LIB_DIR)
VERSIONS = -DBADGE_SC -DSC_TEST -DHW_KEY_COUNT=2 -DLED_T_PB6=1 -DVERSION='"simulator"' -DVERSION_ABBR='"sim"'
OBJDIR = $(BUILD)/obj-$(SPLASH)$(CLOCK)$(GAMES)
HEADERS = $(wildcard *.h stub/*.h $(SRC)/*.h $(SRC)/ble/*.h) ../features.mk

FIRMWARE_OBJECTS = $(FIRMWARE:%=$(OBJDIR)/firmware/%.o)
OBJECTS = $(FIRMWARE_OBJECTS) $(BUILD)/sc.o $(SIMULATOR:%=$(OBJDIR)/%.o)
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

# Keep the public executable paths stable when switching between cached configurations.
.PHONY: $(PROGRAMS)
# The heap of the badge, and one that finds mistakes
$(BUILD)/sim: $(OBJECTS) $(OBJDIR)/heap_badge.o
	$(CC) -o $@ $^
$(BUILD)/sim-guard: $(OBJECTS) $(OBJDIR)/heap_guard.o
	$(CC) -o $@ $^

# The firmware is written for a 32 bit chip, its warnings on a PC say nothing
$(OBJDIR)/firmware/%.o: $(SRC)/%.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -w -fpermissive $(INCLUDES) $(VERSIONS) -include stub/firmware.h -c -o $@ $<

$(OBJDIR)/%.o: %.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -fpermissive $(INCLUDES) $(VERSIONS) -c -o $@ $<

clean:
	rm -r $(BUILD)

.PHONY: test random clean

.PHONY: test-live
test-live: $(PROGRAMS)
	python3 test_live.py $(PROGRAMS)
