# Simulator

Runs the real source of the firmware on a PC, including its `main()`. Time, keys, pins, the task system of the Bluetooth library, the clock and the data flash are simulated in `hardware.c`. The tests press keys, send messages and look at what is on the display.

```sh
make            # builds it and runs all tests, takes a few seconds
make random     # 5000 random messages, key presses and commands
make random SEED=2
```

The simulator builds with GCC on Linux or the Xcode Command Line Tools on macOS. No chip toolchain is required.

## Interactive macOS app

From this directory, run `make gui` to build and open **Badge Simulator**.
You can also open `build/BadgeSimulator.app` directly. Quit and rebuild after changing firmware.
Run `make test-live` with Python 3 to check the app's input and display protocol on both heaps.

- The simulator starts with a learned KEY1 and a sample HELLO message. Hold KEY2 for about a second to enter the menu. Tap either key to move and hold either to select. The keyboard arrows ↑ and ↓ act as KEY1 and KEY2.
- Type up to 213 printable ASCII characters, select an effect and press Return. The app uses the firmware font and passes bitmap packets through the legacy receive handler. Select Scroll left for longer text. If security is enabled, use the PIN from BT-PAIRING.
- Pause freezes simulated time. Restart keeps the simulated flash. Clear resets it. Quitting discards this session. Hold KEY1 to wake after OFF. Use Restart to exit the simulated bootloader.
- The window displays the firmware framebuffer. The single bootloader pixel is a placeholder for the ROM. No physical badge, USB connection or radio is used.

There are two programs. `build/sim` has a heap like the one on the badge: the same rounding and only 2500 bytes. `build/sim-guard` has no limit but finds writes behind the end of a block, writes after `free()` and blocks that are freed twice.

```sh
build/sim -v menu            # one test, with every step
SIM_LOG=1 build/sim menu     # with the log that the badge prints over USB
```

A failed test shows what was on the display.

What it can not show: Bluetooth itself, USB, the LED matrix and what the chip does while it sleeps. It does check which pins could wake the badge up after OFF, and that none of them floats. `tools/badge.py check` tests the Bluetooth part on a real badge.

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
