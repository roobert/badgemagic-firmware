# Bluetooth PIN modes

Use **SECURITY** on the badge. Tap to cycle through the choices and hold KEY1 to select on a two-key badge. On a four-key badge use KEY3 to select and KEY4 to go back.

| Mode | Operation |
| --- | --- |
| DISABLED | Default on a new badge. Nearby clients can control the badge. |
| DYNAMIC | Enter BT-PAIRING to display a new four-digit code. Entering again replaces the previous code. A restart clears the code. |
| STATIC | The badge generates and displays four digits once and stores them in its configuration. Use SHOW PIN to see the code or NEW PIN to replace it. Leaving Static discards the code. |

To recover locally, use SECURITY to select DISABLED or replace a Static PIN. Protect physical access to the badge. Previous configurations with PIN protection enabled migrate to Dynamic, and open badges stay open. Old firmware may reject the new configuration on downgrade.

## Badge Manager

Connect to the intended badge, checking its short ID. For initial setup from Disabled, select SECURITY → ALLOW APP on the badge. For the next 30 seconds the connected client can set a mode once. A disconnect cancels that permission. Keep the badge connected to your own client while granting setup access. Alternatively, select the desired mode directly on the badge.

On a protected badge, enter the current PIN to unlock remote settings. Changing modes or regenerating the PIN saves the current configuration and clears authorization. Manager disconnects after the change. Read a generated code on the badge. The Mac apps do not store PINs.

## Protocol

The badge supports a single peripheral connection. A successful PIN write authorizes that connection for both legacy uploads and next-generation commands, including streaming, power and configuration. Disconnecting clears authorization. Each new Dynamic code invalidates prior authorization. After five wrong PINs, wait 30 seconds before trying again. Reconnecting does not clear the cooldown.

- Read **F058** under **F055** for one byte. Values 0, 1 and 2 mean Disabled, Dynamic and Static. This read never returns the PIN.
- Write four ASCII digits to **F058** with response to unlock. Preserve leading zeros. A rejected request returns an ATT error.
- Write a single byte to **F058** to select a different mode. Value 3 regenerates a Static PIN. The badge requires physical setup permission when open or current authorization when protected.
- For legacy clients, write four ASCII digits followed by twelve zero bytes to **FEE1** before the first upload. Once unlocked, send normal uploads without repeating the PIN. Clients without PIN support require Disabled mode.
- Commands on **F057** require authorization when protected. Wrong PINs and expected PINs are excluded from USB diagnostics.

These controls deter casual interference. The PIN is sent over an unencrypted BLE link and the Static PIN is stored on the device. Do not reuse sensitive codes. This firmware does not enable Bluetooth bonding. The PIN does not protect USB, physical controls or the hardware bootloader.
