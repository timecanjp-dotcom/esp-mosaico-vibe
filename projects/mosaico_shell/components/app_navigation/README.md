# app_navigation

Bottom-edge return gesture recognition, shared by native preview and device.
No hardware or UI dependency. An owner task feeds down/move/up/cancel events
with monotonic milliseconds; initialize context to zero and reset on page change.
A single touch must begin within the bottom 32 pixels, finish at least 80 pixels
up within 1200ms, and never drift over 64 pixels horizontally. A valid release
emits one request to stop the foreground app. Multiple contacts cancel tracking.
Recognition does not itself stop or unload code. Runtime stop completion controls
return to desktop. Device touch event wiring and physical thresholds need hardware
validation; ordinary gestures starting above the bottom edge never request exit.
