#!/usr/bin/python3
"""Talks to a badge with the open firmware over Bluetooth, from Linux.

Needs BlueZ and python3-gobject, which most desktop distributions bring along. The
encoding of the messages comes from hass-badgemagic, get it once with

  git clone https://github.com/romkey/hass-badgemagic tools/hass-badgemagic

  badge.py find                 shows whether the badge can be reached
  badge.py text "Hello"         sends a text
  badge.py demo                 sends the animation from demo.py
  badge.py all-on               sends an image with every pixel on
  badge.py key1                 tells which pin KEY1 was found on
  badge.py key1 forget          forgets it, the next press of KEY1 counts
  badge.py wakeups              tells what woke the badge up when it was off last time
  badge.py check                tests the firmware on the badge, takes about 7 minutes
"""

import argparse
import datetime as dt
import importlib
import struct
import sys
import time
import types
from pathlib import Path

from gi.repository import Gio, GLib

NAME = "LED Badge Magic"
COLUMNS = 44
PACKAGE = Path(__file__).resolve().parent / "hass-badgemagic/badgemagic-ble/src/badgemagic_ble"

if not PACKAGE.is_dir():
    sys.exit("hass-badgemagic is missing, get it with\n"
             f"  git clone https://github.com/romkey/hass-badgemagic {PACKAGE.parents[2]}")

# Only the protocol and the fonts are loaded, the whole package would need bleak too
_package = types.ModuleType("badgemagic_ble")
_package.__path__ = [str(PACKAGE)]
sys.modules["badgemagic_ble"] = _package
legacy = importlib.import_module("badgemagic_ble.protocol.legacy")
ng = importlib.import_module("badgemagic_ble.protocol.ng")
render = importlib.import_module("badgemagic_ble.render")


def uuid(short):
    return f"0000{short:04x}-0000-1000-8000-00805f9b34fb"


MESSAGE, ANSWER, COMMAND = uuid(0xFEE1), uuid(0xF056), uuid(0xF057)
BATTERY, FIRMWARE = uuid(0x2A19), uuid(0x2A26)


class BadgeError(Exception):
    pass


def say(text):
    print(f"{time.strftime('%H:%M:%S')} {text}", flush=True)


class Badge:
    """Connection over BlueZ. Looks for the name only, other devices are left alone."""

    def __init__(self):
        self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
        adapters = [p for p, i in self.objects().items() if "org.bluez.Adapter1" in i]
        if not adapters:
            raise BadgeError("No Bluetooth adapter found.")
        self.adapter = adapters[0]
        self.path = None
        self.characteristics = {}
        self.answers = []
        self.data = b""
        self.subscription = None

    # BlueZ ---------------------------------------------------------------

    def call(self, path, interface, method, args=None, seconds=30):
        return self.bus.call_sync(
            "org.bluez", path, interface, method, args, None,
            Gio.DBusCallFlags.NONE, int(seconds * 1000), None,
        )

    def objects(self):
        return self.call("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects").unpack()[0]

    def entries(self, name=NAME):
        for path, interfaces in self.objects().items():
            device = interfaces.get("org.bluez.Device1")
            if device and name in (device.get("Name"), device.get("Alias")):
                yield path, device

    def connected(self):
        device = self.objects().get(self.path, {}).get("org.bluez.Device1", {})
        return bool(device.get("Connected"))

    def find(self, seconds, name=NAME):
        """Waits until the badge advertises. What BlueZ remembers does not count."""
        old = {self.path} if self.path else set()
        self.disconnect()
        for path in old | {p for p, _ in self.entries()} | {p for p, _ in self.entries(name)}:
            try:
                self.call(self.adapter, "org.bluez.Adapter1", "RemoveDevice", GLib.Variant("(o)", (path,)))
            except GLib.Error:
                pass
        low_energy = GLib.Variant("(a{sv})", ({"Transport": GLib.Variant("s", "le")},))
        for attempt in range(20):
            try:
                self.call(self.adapter, "org.bluez.Adapter1", "SetDiscoveryFilter", low_energy)
                self.call(self.adapter, "org.bluez.Adapter1", "StartDiscovery")
                break
            except GLib.Error as error:
                # right after a disconnect BlueZ may still be busy
                if "InProgress" not in error.message or attempt == 19:
                    raise
                time.sleep(0.5)
        try:
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                for path, device in self.entries(name):
                    if "RSSI" in device:
                        self.path = path
                        return device
                time.sleep(0.4)
            return None
        finally:
            try:
                self.call(self.adapter, "org.bluez.Adapter1", "StopDiscovery")
            except GLib.Error:
                pass

    def connect(self):
        last = None
        for _ in range(4):
            try:
                self.call(self.path, "org.bluez.Device1", "Connect", None, 25)
                break
            except GLib.Error as error:
                last = error
                time.sleep(1)
        else:
            raise BadgeError(f"Can not connect: {last.message}")
        end = time.monotonic() + 20
        while time.monotonic() < end:
            objects = self.objects()
            if objects.get(self.path, {}).get("org.bluez.Device1", {}).get("ServicesResolved"):
                break
            time.sleep(0.2)
        else:
            raise BadgeError("The badge does not tell its services.")
        self.characteristics = {
            interfaces["org.bluez.GattCharacteristic1"]["UUID"]: path
            for path, interfaces in objects.items()
            if path.startswith(self.path + "/") and "org.bluez.GattCharacteristic1" in interfaces
        }

    def disconnect(self):
        if self.subscription is not None:
            self.bus.signal_unsubscribe(self.subscription)
            self.subscription = None
        if self.path:
            try:
                self.call(self.path, "org.bluez.Device1", "Disconnect", None, 10)
            except GLib.Error:
                pass
        self.path = None
        self.characteristics = {}

    # Reading and writing -------------------------------------------------

    def read(self, characteristic):
        if characteristic not in self.characteristics:
            return None
        result = self.call(
            self.characteristics[characteristic], "org.bluez.GattCharacteristic1", "ReadValue",
            GLib.Variant("(a{sv})", ({},)),
        )
        return bytes(result.unpack()[0])

    def write(self, characteristic, data, seconds=15):
        if characteristic not in self.characteristics:
            raise BadgeError("This service is missing. Does the badge run the open firmware?")
        self.call(
            self.characteristics[characteristic], "org.bluez.GattCharacteristic1", "WriteValue",
            GLib.Variant("(aya{sv})", (list(data), {"type": GLib.Variant("s", "request")})),
            seconds,
        )

    def _changed(self, _bus, _sender, _path, _interface, _signal, values):
        value = values.unpack()[1].get("Value")
        if value is not None:
            self.answers.append(bytes(value))

    def ask(self, data):
        """Sends a command and returns the answer of the firmware.

        The answer is always a single byte. Anything longer before it is data.
        """
        if self.subscription is None:
            if ANSWER not in self.characteristics:
                raise BadgeError("The service for settings is missing. Does the badge run the open firmware?")
            path = self.characteristics[ANSWER]
            self.subscription = self.bus.signal_subscribe(
                "org.bluez", "org.freedesktop.DBus.Properties", "PropertiesChanged",
                path, None, Gio.DBusSignalFlags.NONE, self._changed,
            )
            self.call(path, "org.bluez.GattCharacteristic1", "StartNotify")
        context = GLib.MainContext.default()
        while context.iteration(False):
            pass
        self.answers = []
        self.write(COMMAND, data)
        end = time.monotonic() + 5
        while not (self.answers and len(self.answers[-1]) == 1):
            if time.monotonic() > end:
                raise BadgeError(f"No answer to the command {data.hex(' ')}.")
            context.iteration(False)
            time.sleep(0.005)
        self.data = b"".join(self.answers[:-1])
        return self.answers[-1]

    def command(self, data):
        answer = self.ask(data)
        try:
            ng.decode_result(data[0], answer)
        except ng.CommandError as error:
            raise BadgeError(f"The badge reports an error: {error}") from None

    def restart(self):
        try:
            self.write(COMMAND, ng.encode_reboot(), 3)
        except GLib.Error:
            pass  # the badge restarts before it can answer

    def send(self, *messages):
        frame = legacy.encode_frame(messages, dt.datetime.now())
        for packet in legacy.chunk16(frame):
            self.write(MESSAGE, packet)


# Images ------------------------------------------------------------------


def still(image):
    """Two equal images of 44 columns each.

    A message comes in steps of 8 columns, so 44 would become 48. Other versions of the
    firmware then change between the image and a blank one, 88 columns work everywhere.
    """
    page = image.crop(0, COLUMNS)
    return legacy.Message(render.Bitmap.hconcat([page, page]), legacy.Mode.FIXED)


def all_on():
    return still(render.Bitmap.from_strings(["#" * COLUMNS] * 11))


def text_message(text):
    font = render.BdfFont.load(PACKAGE / "fonts/5x8.bdf")
    image = render.render_text(text, font)
    while image.width and not any(image[image.width - 1, y] for y in range(11)):
        image = image.crop(0, image.width - 1)
    if not image.width:
        raise BadgeError("The text is empty.")
    if image.width <= COLUMNS:
        return still(image.pad(COLUMNS, "center"))
    return legacy.Message(image, legacy.Mode.SCROLL_LEFT)


# Commands ----------------------------------------------------------------


def find(badge, seconds=15):
    device = badge.find(seconds)
    if device is None:
        raise BadgeError("The badge can not be found.")
    say(f"Badge found, signal {device['RSSI']} dBm.")


def deliver(badge, *messages, attempts=3):
    """With a weak signal connecting fails now and then, so try again from the start."""
    for attempt in range(1, attempts + 1):
        try:
            find(badge)
            badge.connect()
            badge.send(*messages)
            say("Sent.")
            return
        except (BadgeError, GLib.Error) as error:
            if attempt == attempts:
                raise
            say(f"That did not work: {error} Attempt {attempt + 1} of {attempts}.")
            time.sleep(2)


def key1(badge, forget):
    find(badge)
    badge.connect()
    if forget:
        badge.command(bytes([ng.Command.MISC, 0x03]))
        say("Forgotten. Now press KEY1 once, the badge then shows KEY1 OK.")
        return
    value = badge.ask(bytes([ng.Command.MISC, 0x02]))[0]
    if value == 0x7F:
        say("KEY1 has not been found yet, press it once.")
    elif value > 0x7F:
        raise BadgeError("This firmware does not know the question.")
    else:
        pin = value & 0x3F
        say(f"KEY1 is on P{'A' if pin < 16 else 'B'}{pin} and connects it to "
            f"{'the supply' if value & 0x40 else 'ground'}.")


def wakeups(badge):
    """Reads the log of the badge: what woke it up while it was off."""
    find(badge)
    badge.connect()
    entries = []
    while len(entries) < 32 and badge.ask(bytes([ng.Command.MISC, 0x04, len(entries)])) == b"\0":
        entries.append(struct.unpack("<BBBBI", badge.data))
    if not entries:
        say("The badge has not been off since this firmware was installed, or the firmware "
            "does not keep a log.")
        return
    for what, reset, keys, _, seconds in entries[1:]:
        # Read when it woke up. KEY2 wakes it up on release, so it is not down any more.
        # After sleeping the chip reports 0 here, the datasheet says 5
        reason = {
            1: "the power was gone for a moment",
            3: "the reset pin",
        }.get(reset, "KEY1 was down" if keys & 1 else "no key was down")
        say(f"Woken up after {dt.timedelta(seconds=seconds)}: {reason}. "
            f"{'Switched on.' if what == 0xA3 else 'Stayed off.'}")
    woken = sum(entry[0] == 0xA2 for entry in entries)
    say(f"Woken up and gone back to sleep: {woken} times{' or more' if woken >= 30 else ''}.")


def restart_and_connect(badge, name=NAME):
    badge.restart()
    badge.disconnect()
    time.sleep(3)
    if badge.find(40, name) is None:
        raise BadgeError(f"\"{name}\" does not come back after a restart.")
    badge.connect()


def check(badge):
    """Tests on the real badge what the simulator can not."""
    import demo
    find(badge)
    badge.connect()
    firmware = (badge.read(FIRMWARE) or b"?").decode(errors="replace")
    battery = badge.read(BATTERY)
    say(f"1. Connected. {firmware}, battery {battery[0] if battery else '?'} %.")

    badge.send(all_on())
    time.sleep(4)
    if not badge.connected():
        raise BadgeError("The connection drops after a message.")
    say("2. The message has arrived, the connection holds. Every pixel should be on.")

    start = time.monotonic()
    for n in range(1, 51):
        badge.send(text_message(f"Text {n}"))
    if not badge.connected():
        raise BadgeError("The connection is gone after 50 texts.")
    say(f"3. 50 texts in a row, {(time.monotonic() - start) / 50:.1f} s each.")

    too_large = render.Bitmap.from_strings(["#" * 1288] * 11)
    try:
        badge.send(legacy.Message(too_large, legacy.Mode.SCROLL_LEFT))
    except GLib.Error:
        say("4. A message that is too large is rejected.")
    else:
        raise BadgeError("A message that is too large has been accepted.")

    for _ in range(100):
        badge.command(ng.encode_next_packet())
    badge.command(ng.encode_start_streaming())
    frames = [demo.bitmap(render, pixels, COLUMNS).to_columns() for pixels in demo.frames()]
    start, sent = time.monotonic(), 0
    while time.monotonic() - start < 8:
        badge.write(COMMAND, ng.encode_stream_bitmap(frames[sent % len(frames)]))
        sent += 1
    badge.command(ng.encode_stop_streaming())
    say(f"5. 100 commands answered, streaming at {sent / 8:.0f} frames per second.")

    other_name = "LED Badge Test"
    badge.command(ng.encode_set_name(other_name))
    badge.command(ng.encode_save_config())
    restart_and_connect(badge, other_name)
    badge.command(ng.encode_set_name(NAME))
    badge.command(ng.encode_save_config())
    restart_and_connect(badge)
    say("6. Settings saved twice, both times they were still there after a restart.")

    badge.send(*demo.messages(legacy, render))
    badge.disconnect()
    time.sleep(3)
    if badge.find(20) is None:
        raise BadgeError("The badge can not be found after the demo.")
    say("7. Demo sent, the badge can still be found. All tests passed.")


def main():
    parser = argparse.ArgumentParser(description="LED badge over Bluetooth")
    parser.add_argument("command", choices=["find", "text", "demo", "all-on", "key1", "wakeups", "check"])
    parser.add_argument("text", nargs="?", help="the text to send, or 'forget' for key1")
    parser.add_argument("--dry-run", action="store_true", help="print the image, send nothing")
    args = parser.parse_args()
    try:
        messages = []
        if args.command == "text":
            messages = [text_message(args.text or "")]
        elif args.command == "all-on":
            messages = [all_on()]
        elif args.command == "demo":
            import demo
            messages = demo.messages(legacy, render)
        if args.dry_run:
            for message in messages:
                print(message.bitmap.to_ascii("█", "·"))
                print(f"{message.bitmap.width} columns, {message.mode.name}")
            return 0
        badge = Badge()
        try:
            if messages:
                deliver(badge, *messages)
            elif args.command == "key1":
                key1(badge, args.text == "forget")
            elif args.command == "wakeups":
                wakeups(badge)
            elif args.command == "check":
                check(badge)
            else:
                find(badge)
        finally:
            badge.disconnect()
        return 0
    except (BadgeError, GLib.Error) as error:
        say(f"Error: {error}")
        return 1


if __name__ == "__main__":
    sys.exit(main())
