# app_transfer

Independent package reception/install, composed into app_desktop's sole manager
task. Depends on app_store; the Iris adapter additionally uses esp_iris,
esp_hw_support and FreeRTOS. Root must be mounted already. No partition, NVS or
firmware writes, no general filesystem volume, no automatic version eviction.

create copies root and allocates bounded state; execute borrows request/response
only during the synchronous call. One owner serializes calls with discovery and
ELF loading. destroy closes any upload without deleting files. Large state and
store copy/hash buffers are heap owned. No file I/O runs in GSP/Iris callbacks.
An active reception excludes foreground launch until publish, release or reboot.

## Wire protocol 1

All integers little endian. Iris service 0x4d41, method 1 submit accepts cookie
u32, sequence u32, then a core command (at most 529 bytes total). Method 2 status
accepts no payload. Both return 24 bytes: cookie u32, sequence u32, phase u32,
core result i32, received bytes u32, version u32. Phase 0 idle, 1 pending/running,
2 completed. A submit ACK means queued, not installed. Only phase 2 has a result.

Cookie is a random nonzero boot-local restart guard, not authentication. Host
additionally pins live Device ID, Boot ID, firmware SHA, product and normal mode.
Existing Gateway ownership/develop authorization applies. Sequences start at 1
and advance by one after completion. Identical replay of the latest sequence
does not execute again; changed payload, wrong cookie, stale/future sequence or
concurrent submit is rejected. Only the latest command is retained in RAM.
Counter exhaustion requires reboot. Across-boot exactly-once is not claimed.

| Opcode | Remaining bytes | Effect |
| --- | --- | --- |
| 1 begin | token u32 + manifest.bin (112 bytes) | Validate metadata/CRC, exclusively create incoming directory, sync manifest, open ELF |
| 2 chunk | token u32 + offset u32 + 1..512 ELF bytes | Require matching token/exact next offset; append bounded bytes |
| 3 publish | token u32 | Require length, sync/close, validate SHA/ELF and publish immutable version |
| 4 activate | app ID (49 bytes) + version u32 | Validate published version and switch active pointer; also rollback |
| 5 query | app ID (49 bytes) | Validate/report active version |
| 6 release | token u32 | Sync/close current upload, retain partial files |
| 7 uninstall | app ID (49 bytes) + erase-data u8 (0/1) | Idle owner removes versions, optionally data; upload returns BUSY |

App ID: 1..48 lowercase ASCII letters/digits/underscore, first character letter,
then NUL and zero padding. Token is nonzero, independently host chosen. Metadata
is app_store ABI 2. Results use app_store values plus -4 busy/-5 upload mismatch.
Received count is meaningful for upload operations; version for the relevant
successful operation. Chunk ACK means received, not durable; publish syncs and
fully validates. Any unknown outcome stops host writes, with no automatic retry.
Uninstall returns version 0 on success. Catalog refresh also runs after a failed
uninstall because its marker may already hide the app. UI management pages exclude
RPC writes; HOME and the install page admit them while the runtime is idle.

`.incoming-XXXXXXXX` (token hex), failed publication and activation residue are
never silently reused/deleted. After successful publication only its disposable
incoming ELF/manifest are removed. Cleanup IO failure can therefore mean the
immutable version already exists: inspect before retry. Publication temporarily
needs source plus destination space, roughly twice ELF size. Old versions and
user data are not evicted. Explicit residue inspection/garbage collection remains
pending; release is not deletion or resume.

## Composition and verification

rpc_start registers once after Iris; context/registrations live until reboot.
The manager calls rpc_poll with runtime_is_home; a non-HOME request returns BUSY
without entering the core. Successful activation refreshes mirror discovery/UI.
Other App IDs can be stored; multi-app enumeration/grid remains pending.

tools/install_app_macos.py uses only public mosaico.py commands: passive ownership,
discovery, live identity/inventory, crash/log archives, RPC, then readback. Supply
explicit --device-id, --expected-boot, --expected-firmware and one command:
install SOURCE [--activate], activate APP VERSION, query APP, release TOKEN.
SOURCE contains manifest.json/app.elf. It cannot deploy firmware or migrate the
layout; the upload-capable container must already be running, desktop idle.
Command-per-chunk transport prioritizes inspection over bulk installation speed.

ASan/UBSan production core/store tests cover upload, rollback, partial restart,
offset/token/size/CRC/SHA rejection and data preservation. An isolated production
mailbox test uses Iris/FreeRTOS declarations and a fake executor: replay, sequence,
cookie and foreground exclusion. Host tests cover timeouts, reboot/conflict,
no transport-error retry and live-state preflight. Full IDF link, real-device
installation/concurrency and physical Flash power-cut evidence remain required.
