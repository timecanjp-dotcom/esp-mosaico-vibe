# app_storage

Owns one NOR LittleFS mount at /apps. The app_store partition must be data /
LittleFS at 0x610000 with size 0x8f0000 for the 4 MiB main app layout, or at
0x710000 with size 0x7f0000 for the 5 MiB main app layout. Uses pinned
joltwallet/littlefs 1.23.1.
The first mount never enables formatting. If the VFS maps a mount error to
ESP_FAIL, a read-only LittleFS probe distinguishes corruption from other errors.
A confirmed corrupt filesystem is logged, formatted once, then mounted again.
Formatting resets only app_store and clears its existing apps, photos and
recordings. Wrong partition mappings, read faults and allocation failures do
not trigger formatting. A filesystem that already mounts keeps all its files.

This runs at boot before package writers and UI callbacks. There is no live
unmount or generic format API. If mounting still fails after a format, the boot
reports the error without trying a second format.

Use the [six-app build instructions](../../../../README.md#build-the-six-app-preinstalled-firmware) to build the apps and bundle from source.
The build script sets `MOSAICO_BUNDLED_APPS` to the generated archive.
The build validates the six packages and embeds their compressed bytes in the application
image. After mount, the container validates and activates missing apps through app_store
before starting the desktop. Existing app directories are preserved, including retained
data after an uninstall. A private completion file prevents reseeding after users
uninstall an app. Interrupted seeding retries from its private staging paths on the
next boot. The firmware update leaves the app_store partition out of its write plan.
