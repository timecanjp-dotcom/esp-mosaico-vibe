# app_store

Validated active-package discovery on an already mounted filesystem. Serialized
boot caller; no concurrent package writer may change version files while lookup
and ELF load run. Versions must be immutable. Path construction validates app ID
and bounds before opening files. No repair, fallback selection or deletion.
Return NOT_FOUND for missing active pointer or a pending uninstall; incomplete referenced versions
are INVALID. Output is usable only after OK. Caller owns the record storage.

Internal device records (little endian, independent of compiler struct padding):

- active.bin: ACT2 (4 bytes), version u32, CRC32 over first 8 bytes; 12 bytes total.
- versions/N/manifest.bin: MSAPP002 (8), ABI u32=2, version u32, ELF bytes u32,
  chip u32=32, SHA-256 (32), NUL-terminated app ID (49), reserved zero (3),
  CRC32 over first 108 bytes; 112 bytes total.
- versions/N/app.elf: RV32 little endian, 52 bytes through 4 MiB, exact length
  and SHA-256 must match manifest. CRC detects record damage, not authenticity.
- data/: reserved for user data; lookup never writes it.

Public source packages retain JSON manifests. prepare_device_package.py validates
them and creates device metadata, but does not install or activate anything.
The older Python Store uses active.json as a host prototype; it is not the device
filesystem format. app_transfer supplies the bounded upload protocol and invokes
these APIs from the desktop manager; its hardware validation remains pending.

## Application management

`app_store_catalog` enumerates verified active directories, ignores root files and
symlinks, and chooses the current or next app by ID with wraparound. It has no
fixed count limit; the desktop shows one selected icon with a next-app control.
The desktop manager is the sole owner of catalog, upload, runtime and removal.
It refuses management writes while an app is running or an upload is pending.

`app_store_uninstall(root,id,erase_data)` writes and syncs a one-byte `.uninstall`
policy marker before deleting active pointers and the entire versions directory.
Lookup hides marked apps, and install/activation cannot revive them during
cleanup. Default policy 0 retains `<id>/data`; policy 1 explicitly removes it.
Cleanup never removes the container firmware, sibling apps or the root. Symlinks
are not traversed. Marker removal is last. Failed cleanup retains the marker and
returns an error; explicit retry must use the persisted data policy. Corrupt or
incomplete marker contents require diagnosis rather than an automatic erase.
The app's directory can remain empty after removal; version files and selected
data are reclaimed, allowing same-version reinstall after successful cleanup.
No automatic boot cleanup occurs. Native fault tests cover interrupted deletion,
policy mismatch, sibling isolation, symlinks and same-version reinstall; actual
power-loss behavior remains unverified on hardware.

Device hashing uses pinned SDK PSA SHA-256 with heap-owned buffers/context. Native
tests compile the production parser and use macOS CommonCrypto for real hashes.
Hardware mount, interrupted writes and Flash retention are not proved by host tests.

## Installation transactions

`app_store_install(root, id, version, source)` copies prepared files from a
caller-owned stable source directory into `versions/.N.pending`. It checks the
source first, writes bounded chunks with exclusive creation, syncs and closes
both files, validates the copied package, then renames the directory to
`versions/N`. An existing published version is never replaced. Publication does
not change the active version. There is no automatic eviction, cleanup or format;
I/O errors (including ENOSPC) retain partial staging files for diagnosis.

`app_store_activate(root, id, version)` validates that published version again,
creates/syncs/closes an exclusive `active.pending`, then renames it over
`active.bin`. Explicit rollback uses the same operation with an older version.
A surviving pending directory/record returns EXISTS; it is not silently reused.
There is no automatic fallback after an invalid active pointer.

One caller must serialize all writes with discovery, runtime launch and source
mutation. These functions are synchronous and must run outside the UI task.
Root must already be mounted; the caller owns source files and all path strings
for the call duration. Install/activation calls never delete `data/` or another application's files.
Transient copy state is heap owned and released on every return.

Pinned LittleFS 1.23.1 maps VFS fsync to file sync and VFS rename to lfs_rename,
rejecting rename of open handles. The commit handles are closed before rename.
This uses LittleFS metadata commits, not POSIX directory fsync (not exposed by
this VFS). Host tests prove ordering and failure preservation, **not physical
power-loss durability**. macOS host persistence is not claimed by this API.

`test_store_transactions.py` compiles the production C with ASan/UBSan and
injects short writes, ENOSPC, fsync failure and rename failure; it checks prior
versions, the active pointer, another app, user data and a container sentinel.
The app_transfer RPC endpoint and install_app_macos.py orchestrator now compose
this API using public mosaico.py RPC commands. Full link, layout migration,
real-device installation and power-loss acceptance remain pending.
