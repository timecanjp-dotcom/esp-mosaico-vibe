# app_photo_share

Portable resident-host photo export protocol and QR rendering. Depends on libc
filesystem I/O only; no network stack, ESP-IDF driver, ELF callback or UI global.
`app_platform` owns HTTP and leases system networking; it creates this instance with a container-selected
camera data directory and a 32-hex session token, then handles one request at a time
on its HTTP task. No other task may use/destroy the instance until HTTP is joined.

`photo_share_handle` calls borrowed response callbacks synchronously. headers
precedes sends; send(NULL,0) finishes the chunked response. Nonzero send aborts the
request and closes any photo descriptor. No method deletes or writes files.
The gallery keeps the top 25 IDs below a cursor (24 plus next-page detection),
not a full file index. JPEG sends reuse a 2 KiB instance buffer, capped at 256 KiB.
Only canonical camera names are accepted. Host O_NOFOLLOW rejects symbolic links;
LittleFS does not implement links. Arbitrary paths and unfinished .part are denied.

An optional join_wifi callback enables legacy POST wifi with bounded form fields (32-byte SSID, 0 or 8..63-byte password),
decodes once, rejects duplicates/control bytes/unknown fields, and copies a request
to a one-item owner-task queue via join_wifi. Callback must copy before returning.
Malformed input never reaches Wi-Fi. The current system-backed adapter omits this
callback and registers GET only; the gallery instead directs users to desktop
settings. It uses bounded socket waits and a request deadline. No request logs contain credentials or session URL.

`photo_share_qr` renders a 480-square RGB565 frame from a URL, with a four-module
quiet zone. Its working buffers are temporary heap allocations only when URL
changes; platform display buffers remain leased until GSP's release callback.
The QR generator is Project Nayuki's MIT-licensed C implementation, derived from
pinned LVGL 9.5.0's source. License notices are retained in third_party/*.c and *.h.
Adaptation removes LVGL includes/feature guards and uses standard assert/types;
it does not modify managed_components or add an LVGL runtime dependency.

Minimal usage: create(directory, token), handle(request, response), join HTTP,
destroy(instance). See projects/light_camera/tools/run_checks.py for production
protocol and adapter checks with explicit hardware substitutes. Real network,
phone saving, display scanning and full firmware linking remain device checks.
