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

Create once after GSP starts, then pass the stable service table in the
app_loader_system_driver context. Context/table, board button callbacks and BLE service
live until container reboot. Runtime callbacks and every service API run on the
single app_manager task (24 KiB stack). No worker invokes ELF code. HTTP callbacks
only access host-owned strings, queues and buffers; canvas release callbacks only
clear a host-owned atomic lease. Button callbacks only set atomic input bits.

open_ap acquires a hotspot lease from the resident app_connectivity owner. The
radio driver, station profile, netifs and system event loop survive App close.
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

close first joins HTTP, releases the App hotspot lease, stops/hides canvas,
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

Current camera controls/validation: [direction, filters, refresh and shutter](../../../../docs/light-camera-controls.md).
The optional media tail advertises `camera_filter_count`; the new independent App
rejects hosts without six supported filters. Earlier field offsets and ABI 1 remain intact.
The camera uses a blocking PPA SRM client and the BSP's 640-square crop, 0.75 scale,
sensor mounting transform plus current panel angle; preview and JPEG share those pixels.
The PPA rotation is the BSP mount's 270 degrees minus the panel angle, with vertical
mirroring retained. Do not apply a global 180-degree correction to all four poses.
Camera close drains display and PPA ownership. Sensor/PPA failures retain the instance for cleanup.
The resident platform registers AI click/double-click and a normal-runtime BOOT filter click;
callbacks only set atomic bits and never execute ELF code.
The resident `mosaico_module_interact_keys` service accepts only validated `0x16`
Interaction boards. `KEY_L` requests a camera shutter and `KEY_R` the next filter;
the camera owner consumes these events. Entry/exit discards held or stale keys.
Missing modules retry once per second without disabling the camera. The two GPIO
buttons and slot lease remain owned by the resident container until reboot.
`camera_sound.c` owns the per-camera PCM buffer and open speaker stream on the same owner task.
The underlying speaker is a borrowed BSP singleton retained until reboot; successful file
publication triggers the 60 ms sound, audio failure never rolls back a published photograph.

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

platform_photo_share leases a password-protected AP during the share session for
the phone App. The device's existing station remains connected and supplies the
QR address when available. An AP startup failure preserves the LAN QR route
when the station is available. The temporary lease is released on close.
The HTTP task serves the session URL only on the AP address. That URL grants
read access to paginated IDs, on-demand 96×96 JPEG thumbnails and original JPEGs.
The thumbnail codec and scratch buffers are created on the first request,
reused by the HTTP task and freed after it exits.
An atomic stopping flag rejects work during close. HTTP join precedes freeing
protocol state; GSP fences precede releasing display buffers. Partial startup
retains context for the same retryable close path. No asynchronous ELF calls.
Camera resources are released before transfer and reopened on return. System STA
and its saved profile survive close. See the phone-transfer guide for setup and
hardware validation.

## Radio station management

The optional `mosaico_radio_v1` service is scoped to the foreground
`online_radio` app. Loading its station catalog also starts the shared hotspot
and binds the phone management routes on the AP interface. Playback can use the
system Wi-Fi while these routes are active.
`GET /radio/stations` returns an ETag and a UTF-8 catalog. The first line is
`mosaico-radio-v1`, followed by newline-terminated `name<TAB>address` rows.
`PUT` requires the returned `If-Match` and `X-Mosaico-Radio: 1` headers.
The HTTP task validates the complete catalog and commits one NVS blob before
acknowledging it. A stale revision gets HTTP 412. The header-only catalog
represents an intentionally empty list.

The HTTP task owns the active snapshot and staging buffer. Closing first
drains HTTP and frees both buffers. The system retains the shared AP until
the user switches it off from the desktop. The foreground app
reloads the saved catalog after close, and normal playback uses the system
Wi-Fi lease.

Camera capacity text and estimation are App-owned. Media services expose free
bytes and capture results; the host does not render camera/gallery/share text.

Photo review is a single foreground-owned, read-only service. It closes capture
before allocating its bounded JPEG input and reuses the image decoder/display
leases. Directory scans select neighboring canonical photo IDs without an
unbounded catalog allocation; .part and non-regular files are excluded. Device
LittleFS exports stat and has no symlink support; native builds use lstat.
The image helper reduces and letterboxes only review frames; mirror frames keep
their original full-canvas behavior. UI and file operations never retain an ELF
callback. BUSY during submit or close preserves buffers until the display fence.

Camera facing is host-owned calibration for the folding module, independent of
screen gravity. The current camera App requests a toggle on the foreground task;
the host rejects outstanding frame leases and commits only cam_view/front in
NVS before changing the active transform. Missing/invalid settings fall back to
the existing rear baseline. Front reverses the screen-angle contribution and
adds the reference preview mirror; encoding borrows those same oriented pixels.
Camera close/reopen and review never clear this preference. The hardware has no
published hinge state input, so the UI exposes a manual front/rear selector.

## Independent App UI lifetime

`mosaico_ui_v1` opens one App-owned GSPB embedded in its ELF. The foreground
owner copies it into aligned PSRAM, suspends the desktop on the existing GSP LCD
session, and binds gravity/touch to the new scene. Events queue numeric action
IDs; no renderer, worker or hardware callback points into ELF code. Setters copy
text. `platform.close` drains camera/network/image leases, destroys the App
scene, restores the desktop, frees its bundle/queue, then permits ELF unload.
BUSY retains ownership for retry. Shared display, buttons and connectivity stay
container-owned. The shell shows its mirror waiting page only for `mirror`.

Camera V8+ requires the new UI and media snapshot tails. The old `show_camera`
slot is NULL; V7 and earlier require their matching archived container. Old
packages/data remain stored for paired rollback, not advertised as compatible
with this new host. Future V8+ camera changes include their own layout/font
resources and do not require a host rebuild unless platform services change.

## Reopen and preview budget (2026-11-17)

Capture is explicitly 640×480 UYVY using the pinned SC101IOT VGA/15 fps table.
Each of two video buffers plus the DVP backup requires 614,400 bytes, replacing
1,843,200-byte 720p buffers that failed after reopening despite sufficient total
PSRAM. PPA crops a centered 480-square region at x=80,y=0 with scale 1.0; the
480-square output and existing eight-pose front/rear transform are unchanged.
The App scene idle service interval is 10 ms for Canvas producers. Owner-side
camera_perf logs report processed/submitted rates separately from GSP rendered
fps; the nominal sensor mode is not advertised as measured display throughput.
Capacity estimates refresh on entry and after writes; actual save admission
always checks current storage. Shared codec reconfiguration can emit an I2S
already-disabled notice; structured evidence retains it separately from camera
startup/allocation/runtime errors.

## Camera flash service

The optional `mosaico_media_v1.set_flash(context, enabled)` tail accepts 0/1 on
the foreground owner task. Enable requires a ready sensor and a non-closing
platform; disable remains available during cleanup. The service reuses BSP
flash trigger/stop on the camera module; Apps never access GPIO directly.
`platform_camera_close` turns off the LED before frame/audio/display drains,
including BUSY retries. The camera App selects short still-photo illumination
and owns its bounded settle/timeout policy. Older Apps keep the same ABI prefix.

Shutter PCM samples live in PSRAM: codec writes copy them into I2S DMA. This
keeps the 11,520-byte sample out of scarce internal DMA-capable heap. The BSP
speaker/I2S singleton remains system-owned; each camera session still closes
the codec and frees its PCM buffer before ELF unload.

Shutter output uses volume 80 and explicitly clears codec mute after opening.
On the codec's default curve, the previous 35 setting imposed -32.5 dB before
the quiet synthetic click. Both volume/unmute failures remain cleanup-owned;
the playback log records successful queueing, not proof of audible output.

## Foreground continuous audio

`mosaico_platform_v1.audio` is an optional, size-checked tail. Its ABI 1 table
offers HTTPS MP3 open, a copied status snapshot, volume 0–100 and retryable close.
The foreground owner is the only API caller. `platform_audio.c` owns a worker,
the bounded URL copy, player and codec lease; worker/event/output callbacks are
resident host code. Atomics carry cancellation, state, progress and desired volume;
a mutex serializes codec open/write/volume. UI/ELF code never runs on workers.

Open rejects a concurrent media session, invalid URL/volume or missing system STA
IP. The player uses pinned simple-player 1.1.0, MP3/HTTP only. HTTP request timeout
is 15 seconds. Identity-encoded MP3 body reads use 1-second HTTP and socket
timeouts, retry EAGAIN on the same connection, and fail after 20 seconds without
data. Certificate validation remains enabled; TLS and audio task stacks
use PSRAM. No new Wi-Fi configuration or disconnect is performed. The BSP codec
singleton remains system-owned; closing the stream closes its lease only.
The existing player channel converter keeps output stereo. A live stream changing
mono/stereo otherwise reallocates I2S DMA during TLS playback and was observed
to fail on-device. Sample rates still follow the decoded stream.

Close sets cancellation, aborts the input bus before destruction, and returns BUSY until player destruction has joined the
pipeline/HTTP tasks and closed the codec. Only then is the context freed and ELF
unload allowed. A failed drain retains resources for retry. The common platform
close path also drains audio, including partial App startup failure. Hardware
playback and long-run RAM acceptance are separate from compilation and UI tests.

The 2026-11-17 hardware probe exposed AES DMA bounce-buffer allocation failures
when decrypting PSRAM TLS records. The container profile now selects software
mbedTLS AES, preserving certificate verification without those DMA allocations.
The 2026-11-18 probe also reproduced a hardware SHA1 boot failure in fast-PSK;
the profile uses software SHA as well. The player's task has a 12 KiB PSRAM stack:
the original 4 KiB overflowed during HTTPS setup. These fixes are installed.
An official Espressif MP3 played continuously to completion on-device; that does
not establish live-station stability. See `docs/online-radio.md` for live tests.


HLS URLs ending in `.m3u8` use a private media-list reader and the existing GMF
HTTP hook, with the decoder explicitly configured for TS/AAC. The public audio
ABI 1 table appends a size-checked `supported_formats` field; old function offsets
stay unchanged and new Apps require the HLS bit before loading.

The IO owner parses bounded lists (8 KiB, 16 entries); three media fetch tasks
and one playlist fetch task each own a 64 KiB PSRAM slot and one verified-HTTPS
client. Playlist refresh never blocks delivery of ready media. Semaphores publish jobs and
atomic phases transfer complete buffers to IO in media sequence order. The first
three ready slots prime playback. Failed partial downloads are retried as whole
segments at most twice; incomplete responses are never published. Header/idle
waits are 5 seconds, with bounded connect retries. The main GMF input buffer is
256 KiB in PSRAM; HTTP and fetch task stacks are 12 KiB. Fetch priority stays
below decoding. Only clear MPEG-TS media lists are supported; unsupported HLS
features fail explicitly. No TLS certificate validation is disabled.

Close first cancels the resident session, joins GMF IO/decoder, then wakes and
joins every fetch task before freeing clients, slots and semaphores. Only then
can the App ELF unload. ASan/UBSan and ThreadSanitizer tests compile this exact
reader with pthread HTTP/RTOS doubles, including out-of-order completion,
partial retry, premature EOF, cancellation and partial initialization rollback.

## 感应相机服务

`mosaico_platform_v1.motion_camera` 是可选尾部字段，仅供前台 `motion_camera` ELF 使用。
调用方先检查平台结构大小、服务 ABI 和函数指针。主任务拥有 PIR、相机和显示操作，
不从模块管理任务、渲染任务或摄像头回调进入 ELF。感应模块由 BSP 模块管理器识别，
左右插槽映射到各自 PIR 引脚。普通相机的常驻按键服务已持有模块时，感应相机借用其
插槽信息并使用独立 PIR 引脚。前台退出时归还本次持有的资源。

感应拍摄复用相机取帧、JPEG 编码及原子发布流程，固定写入光影相机的相册目录。
宿主只在该 App 的相机路径内静音，并在退出时恢复系统亮度。感应过程的屏幕置黑保留
触摸输入。取帧超时返回 BUSY，应用可有界重试。文件同步、发布和相机释放都在前台
所有者任务完成。清理成功后才允许卸载。
