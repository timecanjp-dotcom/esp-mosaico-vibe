# app_loader

Hardware-only proof for pinned Espressif elf_loader 2.1.0 and this workspace's
ESP32-S31 SDK. No launcher UI or app installation interface is implemented yet.
app_main calls app_loader_probe once. Each independent ELF receives a versioned
host function table through argv[0], reports its identity/version and returns.
No app task/callback may survive entry return. Loader object and aligned ELF
input are heap-owned; relocation errors clean up before returning. Calls are
single-owner, serial, non-reentrant. Requires heap/log/esp_system/elf_loader.

On this pinned S31 SDK, XiP plus default PSRAM section protection locks the
remaining heap RW. Dynamic ELF code requires the SDK's permissive PSRAM
window, so this prototype disables SPIRAM_PRE_CONFIGURE_MEMORY_PROTECTION
while retaining internal SRAM PMP protection. This is a trusted-code runtime:
PSRAM W^X isolation is not provided. Compile guards reject the known NX-heap
configuration before hardware installation. Log load base/entry for diagnosis.

Probe binaries are copied from development/app-container/out during CMake
configuration and embedded in this proof firmware only. Production packages
must be independently stored/updated; embedding is not the delivery design.
Never install this proof over the working screen-mirroring firmware as though
it were the finished app container. See development/app-container/README.md.

app_loader_file.c additionally implements an ABI 2 runtime driver. It reads
a bounded ELF from an already mounted filesystem, keeps its host function
table on the heap for the image's lifetime, and requires exactly one descriptor
publication. Entry must not start work. Runtime validates identity before start.
The file path and package checksum must be validated by the package store before
calling this adapter; relocation is not a package authenticity check. This
adapter does not mount, format, modify or install storage. Partial load failures
deinitialize the ELF; normal unload is called only after stop drained callbacks.
Host tests exercise the real file adapter with architecture loader stubs under
ASan/UBSan. ESP-IDF compilation and physical storage delivery remain pending.
# Optional device services

app_loader_platform_driver(table) supplies a host-owned platform table through
the ABI 2 host structure's optional tail. The table must outlive every image;
the legacy app descriptor and file-driver entry point are unchanged. Old apps
can use the original host prefix; new apps must check host.size and platform ABI
before calling services. Loader never starts the network or owns platform cleanup.
File-driver failures now use public negative stage codes -10..-18, distinguishing
open/seek/length/input allocation/read/context allocation/init/relocate/publish.
They propagate through app_runtime_open; they remain failures, never BUSY.
Device logs include native errno or relocation/publication details. Descriptors
are not dereferenced for diagnostic string formatting before runtime validation.
