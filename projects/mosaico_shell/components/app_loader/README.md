# app_loader

The container loads independently installed ABI 2 ELF images through
`app_loader_system_driver()`. The package store validates the file and checksum
before calling the loader. The driver reads a bounded ELF from mounted storage,
relocates it, and requires exactly one descriptor publication. The app entry only
publishes the descriptor. The runtime validates identity before calling start and
drains callbacks before unloading. The loader performs no storage writes.

The container owns the service tables and driver context for the lifetime of
loaded images. The loader owns its transient aligned input, ELF context and host
table. An app that only uses the original ABI 2 host prefix still receives it.
Consumers of the optional system and platform tables check the host size and
service ABI before invoking them. All loader calls are serialized by the
container.

On the pinned S31 SDK, loading executable ELF images into PSRAM requires XiP and
the executable PSRAM heap configuration. The production driver checks both at
compile time. Internal SRAM PMP is retained. This is a trusted-code runtime.

File-driver failures use stage codes -10 through -18 for open, seek, length,
input allocation, read, context allocation, initialization, relocation and
publication. The host test exercises the production file driver with
architecture-specific loader stubs, including failed loads and deferred unload.
Historical hardware probes and ABI fixtures are maintained separately from the
container's firmware build.
