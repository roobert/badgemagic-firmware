# Simulator

Requires Zig 0.16.0 for the shared native pairing provider. Run `make test` here for the host tests. After `make b1144c` at the repository root, `sh simulator/test_rv32.sh` there runs the target object with QEMU and checks its stack usage.

Runs the real source of the firmware on a PC, including its `main()`. Time, keys, pins, the task system of the Bluetooth library, the clock and the data flash are simulated in `hardware.c`. The tests press keys, send messages and look at what is on the display.

```sh
make            # builds it and runs all tests, takes a few seconds
make random     # 5000 random messages, key presses and commands
make random SEED=2
```

The simulator builds with GCC on Linux or the Xcode Command Line Tools on macOS. No chip toolchain is required.

## Interactive preview

Badge Simulator lives in the separate badge-simulator repository. It bundles the
host executable built here. Run `make test-live` to check both heaps.

Run `build/sim preview` to exchange newline-delimited requests and responses.
Send `milliseconds keyMask mode reserved payload`, `reset` (preserves simulated
flash) or `clear` (fresh session). Bits 0 and 1 press KEY1 and KEY2.
The reserved field must be -1. Mode -1 ticks, 0–8 render ASCII text, 9 loads one
bitmap sequence and 10 loads three equal loops in order. Encode bitmap
frames as 44 columns of three lowercase hex digits each, top LED in bit 0.
Animated loops require an even frame count, at most 28 frames total.

Responses contain state, result, security flag, heap peak, heap errors
and 44 hex columns. Successful previews append a seventh field with the
accepted 16-byte legacy packets as hex. The simulator never writes hardware.

There are two programs. `build/sim` has a heap like the one on the badge: the same rounding and a conservative 896-byte limit. `build/sim-guard` has no limit but finds writes behind the end of a block, writes after `free()` and blocks that are freed twice.

```sh
build/sim -v menu            # one test, with every step
SIM_LOG=1 build/sim menu     # with the log that the badge prints over USB
```

A failed test shows what was on the display.

The `display_timer` test steps the actual display interrupt and LED driver against simulated B1144C GPIO registers. It checks all four duty settings, column coverage, other pins and the priority configuration. The simulator cannot measure radio timing, USB traffic, actual LED current or chip sleep behavior. It does check which pins could wake the badge up after OFF, and that none of them floats. `tools/badge.py check` tests the Bluetooth part on a real badge.

## Build options

The simulator uses the [B1144C defaults](../B1144C.md#build-options). Run `make test SPLASH=1 CLOCK=1 GAMES=1` to exercise the optional features. Run `make test` to return to the minimal build. The `boot_splash` and `menu_options` tests check startup timing, the available entries and navigation in both directions.

## A new test

Write a function in `tests.c` and add it to the list at the end of the file. Every test starts with an empty flash in a process of its own.

```c
static void my_test(void)
{
	start();                  // boot, and press KEY1 once so that it is found
	send(still(1));           // a message with picture 1
	run(1000);                // let the firmware run for 1 s
	press(&key2, HOLD);
	check(mode == MENU, "holding KEY2 opens the menu");
}
```

A test about OFF needs several starts of the badge. `next_start()` runs a function in a process of its own with the flash as it is, see `off_and_on` for an example.
