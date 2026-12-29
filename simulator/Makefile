# Runs the firmware on a PC, see README.md
#
#   make          builds the simulator and runs all tests
#   make random   random messages, key presses and commands, another run with SEED=2

SRC = ../src
BUILD = build
SEED ?= 1
ROUNDS ?= 5000

FIRMWARE = main animation bmlist button config data flappy font font3x5 game \
	legacyctrl ngctrl offlog pong power resource util xbm util/crc
SIMULATOR = hardware sim tests random live

CFLAGS = -std=gnu17 -g -O1
ifeq ($(shell uname -s),Darwin)
# macOS ucontext declarations and Clang's stricter callback diagnostics.
CFLAGS += -D_XOPEN_SOURCE=700 -D_DARWIN_C_SOURCE -Wno-error=incompatible-function-pointer-types
endif
INCLUDES = -Istub -I. -I$(SRC) -I../CH5xx_ble_firmware_library/BLE
VERSIONS = -DHW_KEY_COUNT=2 -DVERSION='"simulator"' -DVERSION_ABBR='"sim"'
HEADERS = $(wildcard *.h stub/*.h $(SRC)/*.h)

FIRMWARE_OBJECTS = $(FIRMWARE:%=$(BUILD)/firmware/%.o)
OBJECTS = $(FIRMWARE_OBJECTS) $(SIMULATOR:%=$(BUILD)/%.o)
PROGRAMS = $(BUILD)/sim $(BUILD)/sim-guard

test: $(PROGRAMS)
	$(BUILD)/sim
	$(BUILD)/sim-guard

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

APP = $(BUILD)/BadgeSimulator.app
.PHONY: app gui
app: $(APP)/Contents/MacOS/BadgeSimulator

$(APP)/Contents/MacOS/BadgeSimulator: App.m Bluetooth.h Bluetooth.m Artwork.h Artwork.m USB.h USB.m Info.plist $(BUILD)/sim
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	cp Info.plist $(APP)/Contents/
	cp $(BUILD)/sim $(APP)/Contents/Resources/sim.new
	mv -f $(APP)/Contents/Resources/sim.new $(APP)/Contents/Resources/sim
	clang -fobjc-arc -Wall -framework Cocoa -framework CoreBluetooth -framework UniformTypeIdentifiers -framework ImageIO App.m Bluetooth.m Artwork.m USB.m -o $@
	codesign --force --sign - $(APP)

gui: app
	open "$(abspath $(APP))"

.PHONY: test-live
test-live: $(PROGRAMS)
	python3 test_live.py $(PROGRAMS)

.PHONY: test-devices
test-devices: $(BUILD)/sim
	clang -fobjc-arc -Wall -framework Cocoa -framework CoreBluetooth -framework UniformTypeIdentifiers -framework ImageIO test_devices.m Artwork.m -o $(BUILD)/test-devices
	printf '500 0 4 -1 BADGE\n' | $(BUILD)/sim preview | cut -d' ' -f7 | $(BUILD)/test-devices
