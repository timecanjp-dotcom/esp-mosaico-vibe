# app_camera

Portable single-owner photo controller and RGB565 filters for the independent container ELF.
Depends only on the versioned public SDK. Call start, bounded poll with monotonic microseconds,
and retry stop until OK. No worker, IRQ, network callback or DMA references this code.

The service owns each 480-square native RGB565 frame. The controller filters it in place,
presents a copy, optionally encodes/saves that exact image, then returns the lease on every path.
A pending shutter survives BUSY capture; a double-click never also requests a photo.
Photo failures keep saved_count unchanged. stop aborts any unfinished file, then drains hardware.
The instance owns state; filters allocate nothing; frame/JPEG buffers remain host-owned.

`host/` is a macOS adapter for synthetic-camera simulation, not a device driver or real-camera test.
See the application README for current build/validation limitations and deployment requirements.

The optional media tail supplies open_share/poll_share/close_share. On SHARE the
controller drains the camera first, then delegates host-only transfer. Buttons
cannot shoot/change filters during sharing. Closing transfer retries until HTTP
and display are drained, then reopens the sensor and restores the same filter.
If the host has only the original media prefix, capture still works and SHARE
shows an unavailable message. stop closes transfer before the base media service.
