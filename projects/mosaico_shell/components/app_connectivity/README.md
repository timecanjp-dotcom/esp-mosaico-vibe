# System connectivity

Resident owner of Wi-Fi driver/netifs, station profile, AP leases, existing BLE
phone shutter controls and the optional system-v1 App SDK. Boot after NVS; call
poll and all public APIs on the desktop/App owner task. Snapshots are owner-only;
desktop publishes a separately locked copy to UI/RPC. Driver callbacks only set
atomic event bits. Initialization and callbacks remain allocated until reboot;
partial startup must retain any registered callback context and reports unavailable.

Dependencies: ESP-IDF Wi-Fi/netif/event/NVS, existing app_shutter (one NimBLE stack),
esp_http_client/mbedTLS, FreeRTOS, app_runtime SDK. No UI or desktop dependency.

STA settings use namespace mos_connect. Only a candidate that associated with the
requested SSID and received DHCP is committed as one profile blob; previous
credentials survive failed candidates. One saved network, passwords 8–63 ASCII
for secured networks; enterprise/captive portal/hidden SSID setup unsupported.
Normal NVS is not an encrypted credential vault. Snapshots/RPC contain no password.
Scan and connect have 15-second deadlines. Reconnect backs off; repeated auth
failure stops until explicit retry. IP_READY means DHCP, not proven Internet.

App open_ap leases an AP from the resident owner. App close releases this lease,
never deinitializes Wi-Fi or discards the station profile. AP+STA keeps an existing
nonconflicting station link; pending reconnect/192.168.4 subnet conflict suspends
STA during mirroring. No active scan during AP lease, no NAT. Radio coexistence,
throughput, heap and reconnect must still be tested on the actual board.

BLE first stage manages Mosaico-Shutter enable/advertise/disconnect/forget and
existing bonded identities. Off stops advertising and disconnects, retaining the
host stack and bonds. Forget resolves the stored address type on the host task;
connected peers are deleted after termination completes. This is not a generic
BLE scanner, HID keyboard host or Classic Bluetooth profile implementation.

The optional ABI-2 host tail publishes system-v1 without changing sizeof the old
host/platform structures. Apps call connections and async HTTP only from their
owner task. GET/POST copies URL/body, never retains ELF buffers/callbacks. One job,
body<=4096, response<=16384, read<=512 bytes. BUSY until complete; finish releases
the token. Close cancels and returns BUSY until the worker retires, preserving ELF
lifetime. Worker/buffers are lazily allocated, resident and reused. TLS verifies
with the certificate bundle; SNTP starts after DHCP. Each network phase timeout
is 3s and an 8s budget is checked between phases; SDK DNS/blocking phases mean
this is not a hard total wall-time guarantee. Redirects disabled. Apps implement
their URLs, authorization and business response parsing.

Portable verification: test_connectivity.py exercises production HTTP with SDK
fakes; test_runtime.py verifies old and extended loader hosts. check_shell_ui.py
--case connections drives native pointer input with simulated radio results.
The bounded SSID font includes ASCII, kana and GB2312 level-one Han; rare
characters may lack glyphs, but connection uses the original UTF-8 SSID.
Target object compilation is preliminary; full fixed-SDK link/size and physical
Wi-Fi/BLE acceptance are required before deployment.
