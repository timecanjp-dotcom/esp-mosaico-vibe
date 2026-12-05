# app_desktop

Resident gravity service: app_orientation starts after GSP/BSP startup, before
the shell registers input callbacks. Its pointer and ownership stay fixed until
reboot. Shell forwards all contact states atomically; the manager polls gravity
before processing App video/lifecycle work. GSP is fenced and paused only when
a stable new orientation is needed. Hardware rotation is shared by desktop,
installed App video and touch; no per-App rotation state or JPEG change is used.
Read-only 0x4d41 method5 returns ORI1 diagnostics (see app_orientation README).
Together with 3 maintenance + 2 installer + 2 desktop RPCs, this uses 8 handlers.

Device composition for the real square launcher. Owns the GSP UI, BSP display,
screen capture attachment, bounded command queue and one app_runtime. The app
manager task is the sole runtime owner; render callbacks only enqueue requests
without waiting. Tiny snapshot copies use a port critical section; no file I/O,
allocation, network or rendering occurs inside it. Runtime callbacks run in a
24 KiB worker stack and must be bounded. Stop is retried while code remains loaded.

Call start once after NVS and recovery startup. Touch initialization is required
for this gesture-driven container; missing touch prevents healthy acceptance.
A caller-provided mirror record
must already have verified identity/manifest/hash and mounted storage. Strings
are copied. NULL is an empty catalog, not a fake installed App. This component
does not format or modify partitions. Its manager now owns app_transfer and
serializes upload/install/activation with catalog refresh and runtime launch.
Iris callbacks copy bounded messages; file work runs at HOME. Foreground launch
is excluded while an upload owns an open file. Successful activation refreshes
mirror identity/path and UI availability without reboot.

Application management now enumerates verified active packages at boot and after
activation/removal. The legacy mirror-named snapshot/command fields represent the
currently selected App. The desktop displays six verified active App IDs per page,
ordered by ID, with page wraparound and no fixed total catalog limit. The selected
App's executable/version stays separate from the page's visible IDs. Taps and long
presses enqueue an explicit App ID; the owner revalidates its active record before
launch or management. Known camera/mirror IDs have distinct resident vector icons;
other Apps currently use a generic fallback until resource metadata is implemented.
Long press (650 ms) enters management, then explicit delete confirmation. Manager
owns delete/data policy, rechecks idle runtime and no pending uploads, publishes
DELETING, calls app_store_uninstall, and refreshes catalog. Render-task callbacks
only enqueue actions. UI deletion cannot target running code. Install/activation
RPC is admitted only from HOME/install page; management dialogs reject it so the
selected delete target cannot change under confirmation. Removing a running App
over RPC returns BUSY. No uninstall or data erase runs automatically at boot.

Singleton display/context lifetime is until reboot. After hardware/UI startup
begins, failures retain context rather than freeing objects that driver callbacks
may still reference; main keeps Recovery available and does not mark healthy.
No retry-in-place or live desktop teardown is exposed. Success includes a GSP
render fence, not physical panel or iPhone acceptance. Real storage discovery,
video display ownership and physical touch/multitouch validation remain pending.
# Launch diagnostics

Iris service 0x4d41 method 3 takes one byte: 1 queues open, 2 queues home.
ACK DPA1 means queued only; an unknown ACK must not be automatically replayed.
Method 4 has empty payload and returns 36 little-endian bytes: DPS1, page u32,
UI error u32, last runtime result i32, installed u32, version u32, free internal
bytes u32, first platform error i32, open-attempt counter u32. Snapshot fields
are protected by the desktop lock. The callback does no file/network/app work;
the manager increments attempts only when actually processing an open.
Diagnostics are volatile and require separate live Boot ID/firmware checks.
The deployment checker sends one open and waits for a newer attempt and two
seconds of stable WAITING/OK; a queued request is never called startup success.

## System settings and diagnostics

Connection UI commands carry bounded SSID/MAC/password copies in the manager
queue; targets are pinned by identity, not transient scan indexes. The manager
polls app_connectivity and publishes locked, credential-free snapshots. Password
queue copies are cleared after processing. System settings require idle App runtime
and no active install. Existing install/uninstall and mirror lifecycle stay serialized.

The desktop, settings and hotspot pages show the system status bar. Its network
icons use the published connection state, and the battery graphic uses the BSP
fuel gauge. The clock uses SNTP-synchronized time with the local UTC+09:00 offset.
Before synchronization the clock shows `--:--`. The desktop worker samples time
once per second and the battery every 30 seconds while the status bar is visible.

Method 4 with payload byte 01 returns 128-byte CON1 (empty DPS1 unchanged):
revision u32@4, Wi-Fi state u32@8, flags u32@12, Wi-Fi error i32@16, BLE error
i32@20, SSID33@24, IP16@57, BLEname32@73, peer18@105, bonds u8@123, scan count
u8@124, reserved125..127. Flags: STA1, AP2, scan4, BTavailable8, BTon16,
BTconnected32, encrypted64, pending128, savedSTA256, suspended512, advertising1024.
No credentials, driver calls or mutations from the RPC callback. Verify firmware
and Boot ID independently; IP state does not certify Internet availability.

Method 3 also accepts byte 01 followed by 1–48 ASCII App ID bytes (no NUL) to
select/open that installed App through the same desktop owner queue. IDs follow
store syntax. Existing one-byte open/home requests are unchanged. Submission
only queues intent; method 4 must confirm the selected version and successful
WAITING state. This allows `mosaico.py iris rpc` to repeat real App lifecycle
checks without requiring a physical tile tap after each firmware reboot.
