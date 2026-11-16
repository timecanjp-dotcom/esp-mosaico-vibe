# app_platform

Container-owned, versioned hardware services for independently linked Apps.
The mirror ELF owns its endpoint/SSID/password choices, protocol metadata,
frame admission, scaling state, consumer-key policy and lifecycle. This component
has no app_receiver_start entry point and contains no mirror business controller.

Dependencies: app_runtime publishes the portable SDK headers; ESP-GSP remains
the only LCD/touch presenter, with ESP-IDF Wi-Fi/netif/HTTP/JPEG and BSP buttons.
The existing generic BLE consumer-control implementation is shared read-only from
iphone_screen/components/app_shutter, retaining Mosaico-Shutter pairing behavior.

## Ownership and service calls

Create once after GSP starts, then pass the stable service table to
app_loader_platform_driver. Context/table, board button callbacks and BLE service
live until container reboot. Runtime callbacks and every service API run on the
single app_manager task (24 KiB stack). No worker invokes ELF code. HTTP callbacks
only access host-owned strings, queues and buffers; canvas release callbacks only
clear a host-owned atomic lease. Button callbacks only set atomic input bits.

open_ap copies strings and starts a RAM-configured AP. lwIP/event loop are system
services retained across App close; the AP/netif/Wi-Fi driver are per-App resources.
open_http copies route/content-type/response-header choices and starts one server
with 8 KiB stack, 2-second socket waits and a 3-second total body receive budget.
Three preallocated payload buffers and a one-item latest queue replace stale
uploads. take_upload leases exactly one buffer until matching release_upload.
set_info copies bounded JSON/header values under a short lock; network sends run
outside it. No hot-path allocation is performed after initial resource creation.

present_jpeg lazily creates one hardware decoder, one aligned compressed input
and two aligned 480-square RGB565 output allocations. Validate image dimensions
before decode. JPEG driver RGB order is big endian; GSP canvas is native little
endian, so pixels are swapped exactly once and 240-square input expands backwards
in place to 480-square. This preserves the accepted transport-size baseline.

The scene's native raw canvas borrows output bytes until its release callback.
Both borrowed means BUSY/drop rather than overwriting a live frame. The generic
driver never draws the LCD directly, replaces its IRQ callback or initializes a
second panel. GSP's official two-buffer TE compose pool overlaps composition
with full-frame transfer; screenshot/input and bottom-edge navigation stay live.

close first joins HTTP, then drains/deinitializes AP/Wi-Fi, stops/hides canvas,
and waits for the GSP render/presenter fence and all release callbacks before
freeing image resources. A failed/unfinished stop returns BUSY and retains memory;
no forced task deletion, callback into unloaded ELF or live DMA buffer free.
The runtime retries stop before unloading code. Partially failed startup follows
the same close path. Allocation failures return ERROR with retained owner state
available to close. This driver assumes exclusive ownership of the single AP
while an App is active; no parallel package writer/foreground App is permitted.

## Validation limits

ASan/UBSan tests execute the real App against explicit service fakes and production
image ownership logic against JPEG/GSP fakes: start failure, BUSY stop, reopen,
admission/release, scaling/HID, two-buffer exclusion and failed submit/allocation.
Production pixel conversion tests check RGB565 red/green/blue and every expanded
pixel. Native GSP UI tests show a real solid-green fixture frame and exercise
swipe-home/reopen; this fixture does not simulate camera or Wi-Fi behavior.

The ELF has no ESP-IDF imports and is linked with --no-undefined. Target compiler
object checks do not replace full SDK linking. Real iPhone streaming, physical
colors/frame rate, BLE pairing, memory pressure and close under network load
still require device acceptance. Submitted-frame metrics are explicitly named
submitted/submit_fps_x100/submit_us; they are not claimed as physical LCD FPS.


## Optional photo service (development, not yet device-validated)

`mosaico_platform_v1.media` is an optional tail extension with its own ABI/size.
The selected foreground ID is set by the desktop only while runtime is HOME.
The platform owns the BSP camera, aligned capture/encode memory, two GSP display
leases and one scoped photo file. The ELF owns filters, shutter policy and photo
state, never the LCD, raw NAND, or a private ESP-IDF symbol. See light_camera's
README for the explicit build and validation limitations.

Capture converts UYVY to native 480-square RGB565. present copies to a free host
buffer; encoder expands the same filtered frame to explicit BGR24 for JPEG.
Sensor frames are returned synchronously; failed return is retained for close
retry. close fences GSP before freeing pixels or deleting the sensor/encoder.
File publication syncs/closes a new .part before rename, preserving failures
and refusing old-name overwrite. At least 512 KiB free space remains reserved.
No photo/ELF callback executes on an asynchronous hardware task.

## Optional phone transfer

platform_photo_share owns a per-session hotspot, RAM-configured STA, HTTP service
and file/QR adapter. It uses app_photo_share's scoped portable protocol. The HTTP
task only touches its request buffers and a one-item provisioning queue; owner
poll applies Wi-Fi changes and updates the GSP scene. An atomic stopping flag
rejects ongoing/new work during close. HTTP join precedes freeing its state;
GSP fences precede releasing display buffers. Network initialization failures
retain context for the same retryable close path. No asynchronous ELF calls.
Credentials are not saved to NVS; AP remains available while joining a LAN.
Transfer pauses and releases the camera; returning reopens capture. See the
application's phone-transfer guide for explicit simulated/device boundaries.
