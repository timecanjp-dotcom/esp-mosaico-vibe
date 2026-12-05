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

The flash button selects still-photo illumination, initially off on every start.
The optional `set_flash` media tail is size/pointer checked before selection.
The optional `delete_review` tail is checked before showing gallery deletion.
The App owns confirmation and freezes navigation while it is open; the host
checks the expected photo ID and deletes only that foreground App file.
Cancellation and stale confirmations never delete. Successful deletion refreshes
the gallery and marks the capacity estimate dirty for return to the camera.
Shutter enables the LED, continues draining preview frames for 200 ms, turns the
LED off after acquiring the still pixels, then encodes/saves. A one-second
no-frame timeout, capture error, review/share transition, facing change and stop
cancel illumination; a failed off retains ownership for cleanup/retry. Low space
rejects the shutter before lighting. Preview is never a persistent torch mode.
The App owns selection/timing/UI; the host owns GPIO and forces off before any
retryable resource drain. Native simulation verifies state/timing, not real light.

The App scene uses the confirmed Vibe palette, round back targets, an orange
flash state, a circular shutter and aligned capacity/filter labels. Review can
open photo transfer after its display leases drain. Both still pictures and
live RGB565 frames retain their original dimensions; only the static black
placeholder uses automatic lossless compression.

The canvas image retains 480×480 source geometry inside a clipped y=84..374
viewport. Headers/footers own the remaining pixels; saved JPEGs remain full size.
