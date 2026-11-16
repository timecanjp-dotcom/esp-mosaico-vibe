# Container entry

`container_main.c` implements the independent ELF entry `int app_main(int argc, char **argv)`.
It checks lifecycle ABI 2, platform ABI 1's optional media tail, media ABI 1 and all required
function pointers, publishes one descriptor, then returns. start/poll/stop compose the portable
app_camera controller and host services. This directory has no standalone firmware startup,
FreeRTOS task, display initialization or direct ESP-IDF imports.
