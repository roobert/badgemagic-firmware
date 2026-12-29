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
- The window displays the firmware framebuffer. The single bootloader pixel is a placeholder for the ROM. Previewing alone does not write to physical hardware.

There are two programs. `build/sim` has a heap like the one on the badge: the same rounding and only 2500 bytes. `build/sim-guard` has no limit but finds writes behind the end of a block, writes after `free()` and blocks that are freed twice.

```sh
build/sim -v menu            # one test, with every step
SIM_LOG=1 build/sim menu     # with the log that the badge prints over USB
```

A failed test shows what was on the display.

What it can not show: Bluetooth itself, USB, the LED matrix and what the chip does while it sleeps. It does check which pins could wake the badge up after OFF, and that none of them floats. `tools/badge.py check` tests the Bluetooth part on a real badge.

## Devices in the macOS app

The left side runs the simulated firmware. The right side controls physical devices. Previewing, restarting and clearing affect the simulator only.

### Bluetooth

1. Switch on a badge, click **Scan** and allow Bluetooth access if macOS asks. The app scans for service FEE0 for 15 seconds. The short ID is local to this Mac and differs from the USB chip UID.
2. Click **Connect** for each badge. Check the model, firmware and battery. Upload requires a BM1144 or BM1144-C model and a writable FEE1 characteristic. If an app on another device is connected, disconnect it first.
3. Click **Preview text** or **Import image**. The import panel accepts PNG, JPEG, BMP, TIFF and GIF. Images are fitted to 44 × 11 and thresholded. Use the dark-pixel option for dark drawings on a light background. Animation playback uses 125 ms per frame. GIFs are sampled to an even count of at most 28 frames so 8-column padding does not add a blank page. Individual GIF frame delays are ignored.
4. Check the preview name in the sidebar. Editing the input alone leaves the last preview selected. If SECURITY is enabled, enter the current BT-PAIRING PIN for the first upload on that connection.
5. **Send preview** replaces the selected badge's stored messages. Each badge gets an independent snapshot, with its clock timestamp updated at send time. Each 16-byte write waits for a response. An acknowledgement confirms receipt, not what the LEDs displayed.

Switching to USB disconnects the Bluetooth clients. Complete any active uploads before switching. Use `make test-devices` on macOS to exercise import, the Bluetooth queue and USB safeguards with test doubles. These tests do not access a physical device.

### USB firmware

The updater uses wchisp in ~/.cargo/bin, /opt/homebrew/bin or /usr/local/bin. Only use a known two-key B1144C USB-C board with an 11 × 44 display. Chip ID alone cannot confirm the wiring. Disconnect other ISP devices.

- The updater looks for the integrated single image in the checkout. Choose a different trusted file with **Choose .bin**. The original fabi5 and integrated 9345582 binaries are recognized by SHA-256. New `make b1144c` builds generate a matching .bin.b1144c checksum file. Keep the two files together. A local checksum detects accidental mixups and corruption, not malicious replacements. OTA slot images are unsupported.
- **Detect badge** runs a read-only probe. Hold KEY2 for about three seconds until a single pixel appears. Check the CH582 UID, bootloader 02.40 and image before selecting **Review firmware update**.
- **Update firmware** authorizes chip configuration reset and code flash replacement. Recovery is not guaranteed. If ISP timed out, hold KEY2 again within 30 seconds. The updater checks for the same chip before configuration and again before flashing. Keep it connected through verification.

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
