# Bluetooth security

**Disabled** allows any nearby client to control the badge. **Paired** requires a bonded, authenticated and encrypted Bluetooth connection. The badge still advertises its name and exposes model and battery information. USB and physical controls are independent of Bluetooth access.

## First connection

1. Disconnect active clients. On a two-button badge, tap to move and hold KEY1 to select.
2. Select SECURITY → PAIRED. Reopen SECURITY and select PAIR NEW. The BT-PAIRING shortcut also opens enrollment in Paired mode.
3. Connect within 60 seconds. Type the six digits shown on the badge into the operating system pairing dialog, including leading zeros. Hold KEY1 to cancel.
4. Disconnect and reconnect to check bond reuse. Only one host connection is supported at a time. Trust applies to the host and may be shared by its apps.

Use SECURITY → FORGET ALL to revoke stored bonds and stay in Paired mode. Remove stale pairing records on the host as well. Selecting DISABLED clears trust and allows open access. Existing protected settings migrate to Paired with the old code discarded. Open settings and blank devices default to Disabled. Invalid nonblank settings default to Paired.

## Protocol

Read F058 under F055 before uploading or subscribing. This read-only status returns 0x10 for Disabled and 0x11 for Paired. Insufficient authentication on a protected read lets the host initiate Bluetooth security. The badge accepts new pairing only during local enrollment. Do not send credentials to F058 or FEE1. Wait for successful status discovery before sending commands. There is no application unlock operation.

The WCH bond manager uses four 256-byte data flash pages starting at 0x6000. The EEPROM callbacks follow the [WCH HAL example](https://github.com/openwch/ch583/blob/main/EVT/EXAM/BLE/HAL/MCU.c). The build requests Secure Connections and authenticated passkey pairing. Verify negotiation, persistence after reboot, revocation and host behavior on hardware before deployment. The simulator injects link flags and callback events and cannot establish a real Bluetooth bond.
