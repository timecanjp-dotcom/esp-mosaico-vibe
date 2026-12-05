# app_motion_camera

Portable foreground controller for the setup, countdown and armed views.
It uses the shared scene and device service tables; it owns no peripherals.
The container's desktop task calls init and poll with a monotonic microsecond
clock. Each poll drains a bounded batch of GSP events, advances the sensor
state and retries a pending capture for up to one second. A return request
preempts capture. The resident platform closes sensor, camera and UI services
and restores brightness before the ELF can be unloaded.

Call `app_motion_camera_init` with validated media, motion and UI services,
then call `app_motion_camera_poll` from the foreground owner task.
The desktop adapter uses the same controller and supplies simulated services.
