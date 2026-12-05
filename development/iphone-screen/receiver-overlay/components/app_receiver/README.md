# app_receiver

Owns SoftAP, HTTP JPEG ingestion and raw LCD output. Call app_receiver_start()
once after NVS/Iris startup. No GSP/LVGL task may access its panel.

HTTP owns one receive buffer. A fixed three-buffer pool feeds a single-entry
latest-frame queue; stale queued frames are returned to the pool. The render
task copies a queued JPEG into decoder-owned DMA input, returns its pool
buffer, and exclusively owns decoder, RGB output, LCD full-frame output and DMA semaphore.
The panel ISR only releases that semaphore. Startup failures stop HTTP, delete
buttons/queues and release allocated resources; renderer starts last. No runtime
teardown/restart is exposed. A stuck DMA retains its display context until reboot.

Accepts 240×240 or legacy 480×480 baseline JPEG, up to 262144 bytes. The 240
image is enlarged 2× in RGB565 wire order. POST /frame acknowledges `queued`,
which means accepted, not displayed. GET /info advertises stream_edge=240 and
reports actual displayed count, measured fps_x100, latest render_us and stale
frame drops. No video is persisted. No credentials/NVS/layout changes.

Receive deadline: 3 seconds; JPEG timeout: 1 second; DMA timeout: 2 seconds
per frame. One pending frame bounds queued latency. Socket TCP_NODELAY reduces
small-packet buffering. Short-press AI cycles fit → 1.5× fit → fill; atomic mode
travels in X-Mosaico-Scale response headers. Reboot resets to fit. Requires the
updated iPhone app, which accepts queued replies and negotiates stream size.

The 240-square decoder output is expanded in-place backwards to 480-square.
One full-frame draw lets the pinned SPI LCD driver queue its internal chunks;
RGB stays owned until the final DMA callback. Timings split decode_us, scale_us
and lcd_us. The BSP retains 40 MHz and internal DMA staging for PSRAM input.
