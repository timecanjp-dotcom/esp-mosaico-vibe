# app_runtime

Single-owner, portable foreground application lifecycle. Depends only on the
public lifecycle ABI and an injected image loader, not UI, ESP-Iris or storage.
One image can be loaded. Validate its identity/ABI before start; retain its
descriptor and context until stop reports all work drained. BUSY or failed
stop keeps code loaded and blocks opening another app or destroying runtime.
poll retries stopping on later owner-task iterations. All callbacks must be
bounded; the runtime cannot safely preempt a callback that never returns.

Use create(driver), open(path, expected_id, version), poll(), close() and finally
destroy(). A failed open can leave STOPPING after partial startup; caller must
inspect state and keep polling. Never discard a BUSY runtime. Loader load must
clean partial failure itself; unload is infallible and must not execute app code.
No UI/framework dependencies. Host tests compile this exact C implementation.
Not yet wired into boot or verified on-device. Existing ABI 1 probes remain intact.
