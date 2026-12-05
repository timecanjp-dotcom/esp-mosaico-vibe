# app_orientation

Resident gravity-based screen orientation for the container and all canvas-based
Apps. Owns the onboard BMI270 until reboot, borrows the existing GSP handle and
BSP display/touch, and uses no additional task. Depends on ESP-GSP, BSP, FreeRTOS
and logging. Boot once after GSP starts; app manager calls poll with monotonic ms.
Render-task pointer observer only stores an atomic contact flag. Status copies
use a short lock; sensor I/O, rotation and logging never run under that lock.

The portable filter accepts acceleration in g in screen right/down coordinates.
Resting acceleration points upward. Stable -Y/+X/+Y/-X map to BSP angles
0/270/180/90 respectively. BSP 90 maps logical UP to -X; 270 maps UP to +X. BSP exposes raw BMI axes. The board adapter now applies (-X,-Y,Z) before the
filter: the latest deployed four-pose trial was uniformly upside-down, requiring
180-degree in-plane compensation. Raw X/Y/Z remain unchanged in diagnostics.
This board-level correction is inferred from the two deployed versions and user
photos, rather than a direct measurement of chip package orientation. The generic
BSP matrix test proves angle conventions only; actual physical mapping still
requires the real four-pose acceptance test. Keep this adapter correction separate
from the filter so another board's mounting can be mapped without changing it.

Samples are 50ms apart. Low-pass coefficient 0.25, magnitude squared 0.42..1.82,
in-plane projection squared >=0.35, dominant-axis ratio >1.35, dwell 250ms.
Flat, diagonal, shock, NaN, >200ms sample gaps and backwards time reset dwell;
ambiguous poses retain the existing screen angle. Flat-on-table rotation around
gravity has no defined up direction; it intentionally retains the previous angle.

On a stable new angle with no active touch, pause GSP (500ms bound), retire its
presenter/SPI fences, recheck touch, then call bsp_display_set_rotation. BSP
updates CO5300 MADCTL and touch transforms together. Resume forces a full redraw.
Presenter rotation stays zero to avoid double rotation. JPEG buffers, frame
ownership, quality and 480×480 geometry are unchanged. Hardware rotation adds no
per-frame pixel transform; real sustained FPS and TE behavior still need testing.
The viewfinder, desktop, waiting page, overlays and return button share the panel.

IMU unavailable is nonfatal, with enabled=false/error in status. Failed sensor
reads reset dwell. Pause/rotation failures back off 1 second; failed resume retains
the exact pause token and retries resume before further panel or sensor operations.
Contexts/IMU/tokens are retained until reboot; no force-free, stop/start or singleton
reinitialization is exposed. All poll calls must be serialized with App video
submission on the owner task. Do not call from render callbacks or ISR.

Iris service 0x4d41 method5 is read-only with empty input. 32-byte LE output:
ORI1, enabled u32, applied degrees u32, stable target u32, last error i32, X/Y/Z
float32 g. It does not certify physical orientation, mapping or actual LCD FPS.
`test_orientation.py` tests the production filter and owner with explicit hardware
fakes: four directions, noise guards, transfer fencing, contact races, retries and
nonfatal sensor failure. Device deployment performs a bounded valid-sample check;
user must still turn the actual board and verify touch/streaming in all four poses.
