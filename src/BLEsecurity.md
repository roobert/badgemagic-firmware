# Bluetooth security

**OPEN TO ALL** allows any nearby client to control the badge. **PAIRED ONLY** requires a bonded, authenticated and encrypted Bluetooth connection. The badge still advertises its name and exposes model and battery information. USB and physical controls are independent of Bluetooth access.

## First connection

1. Disconnect active clients. On a two-button badge, tap to move and hold KEY1 to select.
2. Open BLUETOOTH. If another client is connected, choose DISCONNECT first. If SECURITY shows OPEN TO ALL, hold to require pairing. The badge selects PAIR NEW. Hold it to start pairing.
3. Connect within 60 seconds. Type the six digits shown on the badge into the operating system pairing dialog, including leading zeros. Hold KEY1 to cancel.
4. Disconnect and reconnect to check bond reuse. Only one host connection is supported at a time. Trust applies to the host and may be shared by its apps.

Use BLUETOOTH → FORGET ALL to revoke stored bonds and stay in Paired mode. Remove stale pairing records on the host as well. Holding SECURITY while it shows PAIRED ONLY asks ALLOW ALL? A second hold clears all pairings and allows anyone nearby to control the badge. Tap to cancel. Existing protected settings migrate to Paired with the old code discarded. Open settings and blank devices default to Disabled. Invalid nonblank settings default to Paired.

SECURITY always shows the current access rule above it. Other entries alternate the trust state with the radio state. ADVERTISING means the badge can be discovered. PAIRED followed by a number counts stored bonds. TRUSTED means this link has access. CONNECTED alone does not establish trust. The bottom row shows the selected action. Confirm FORGET ALL with a second hold, or tap to cancel.

Use Badge Manager → Badge settings → Scan for badges during the countdown. Discovery uses the advertised FEE0 service. There is no need to select the badge in the system Bluetooth list. If the badge shows FLASH USB, install through an SC1-aware Manager. FLASH ERR indicates boot counter storage failed. BT CONFIG means the stack rejected security setup. Neither error permits enrollment.

## Provisioning

The firmware template contains a single empty 32-byte field. Manager supplies a new random seed at installation. The seed lives in code flash. Protect physical and programming access. Two alternating EEPROM pages at 0x6400 and 0x6500 record a verified boot counter. HMAC-SHA-256 derives separate blocks for private scalars and passkeys from the installation seed and boot and request counters. Do not restore an older EEPROM snapshot or erase EEPROM without reprovisioning. The provider uses Zig standard library P-256 and AES-CMAC and the [Bluetooth Core, Vol 3 Part H](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/host/security-manager-specification.html) test vectors.

## Protocol

Read F058 under F055 before uploading or subscribing. This read-only status returns 0x10 for Disabled and 0x11 for Paired. Insufficient authentication on a protected read lets the host initiate Bluetooth security. The badge accepts new pairing only during local enrollment. Do not send credentials to F058 or FEE1. Wait for successful status discovery before sending commands. There is no application unlock operation.

The WCH bond manager uses four 256-byte data flash pages starting at 0x6000. The EEPROM callbacks follow the [WCH HAL example](https://github.com/openwch/ch583/blob/main/EVT/EXAM/BLE/HAL/MCU.c). The build requests Secure Connections and authenticated passkey pairing. Verify negotiation, persistence after reboot, revocation and host behavior on hardware before deployment. The simulator injects link flags and callback events and cannot establish a real Bluetooth bond.

## If pairing stops

The badge prepares a fresh public key before starting the countdown. During PAIR NEW the badge requests security on connection through the WCH bond manager. Outside that window, new pairing is disabled. Studio reads F058 on its own before requesting any other characteristics. A disconnect during this read shows the elapsed time in Studio.

Record the badge's **error label**, never the passkey. DROP xx means the link ended before the pairing callbacks started. LINK xx means it ended during pairing. Both use the controller's disconnect reason. PAIR xx is the pairing callback status and CODE xx means the stack rejected the local passkey response. These numbers are hexadecimal. SC REQUIRED means the badge rejected an incomplete secure pairing. EXPIRED means the local enrollment window closed.

On protected connections, including reconnections with a saved bond, the badge requests a 15–30 ms connection interval, zero peripheral latency and a six-second supervision timeout if the initial timeout is shorter. The host decides whether to accept the request. The 60-second pairing window is independent of this link timeout.
