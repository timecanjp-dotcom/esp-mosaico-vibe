# app_shutter

Experimental BLE HID consumer Volume Increment peripheral, using the pinned
ESP-IDF NimBLE and esp_hid components. Depends on bt/esp_hid/esp_event/FreeRTOS;
main calls app_shutter_start once after NVS and the receiver's event loop exist.
Its singleton owns HID and worker lifetime until reboot; partial initialization
failure frees created objects and requires reboot before another start attempt.
It never erases NVS, existing BLE bonds, Wi-Fi credentials or retained firmware.

NimBLE owns encrypted connection state, published atomically. A button double
click calls the nonblocking app_shutter_trigger; the worker sends one 1-byte
consumer Volume+ press and a release after 80 ms, coalescing repeated triggers
for 300 ms. No reports are sent while unpaired/unencrypted; no camera media is
transmitted. Bonding uses LE Secure Connections Just Works (no passcode input),
persists up to three peer bonds in NVS (the SDK default), with only one live connection, and does not claim MITM protection. First pair/re-pair
requires the user to operate iPhone Bluetooth settings. Repeat pairing never
silently deletes an existing bond. Pairing recovery must be diagnosed separately.

Advertising name: Mosaico-Shutter, generic HID appearance, HID service 0x1812.
Advertising interval: 100–150 ms while disconnected; stops while connected.
Report map: report ID 1, one Volume Increment bit and seven constant bits.
No BLE central/scanner or Classic Bluetooth is enabled. BLE is hardware-only;
syntax checks cannot validate iOS HID compatibility or SoftAP coexistence.

Camera must be foreground, preferably Photo mode. Outside Camera the key can
raise media volume. Double-click is an experimental remote shutter, not an
app-controlled photo-save acknowledgement. Verify physical shutter operation,
one photo per double click, reconnect and video performance on the user's phone.
Single-click zoom uses the existing BSP gesture classifier; it is not fired for
a classified double-click. RESET/power/boot buttons are not used.
