# Resident Interaction keys

Mechanical `KEY_L`/`KEY_R` input for an EEPROM-validated Interaction board (`0x16`).
Uses the existing module manager, BSP slot mapping and `espressif/button` 4.2.3.
The canonical left-slot GPIO13/12 map to GPIO11/10 in the right slot. Keys are
active-low; `iot_button` supplies pull-ups, sampling and debounce. This component
does not initialize touch sensing, LEDs, PIR, ADC or IR resources.

One container-owner task calls `start`, `set_active` and `take`. The service owns
one exclusive slot lease and its GPIO/button objects until reboot. Timer callbacks
only update atomics in resident static storage; no callback points into an App ELF.
Absence before discovery is retryable. Once any button callback is registered,
partial initialization retains its context/lease until reboot instead of freeing
objects still reachable by the shared timer. If no button was created, claim
rollback is attempted; failed rollback also retains ownership until reboot.

Call `set_active(true)` on camera entry, `take` during foreground polling, and
`set_active(false)` on exit. Each debounced press produces one L/R bit, without
hold-repeat. Activation discards old events and ignores keys already held until
release. Removal or an invalid descriptor suppresses events; reinserting a valid
Interaction board in the same claimed slot resets the baseline. Other module
types cannot take that resident lease until reboot. Repeated presses of the same
key between polls coalesce.

`projects/light_camera/tools/test_external_keys.py` executes this implementation
with explicit hardware/timer fakes and ASan/UBSan. It covers slot/type selection,
held keys, release, foreground changes, removal, reconnection and initialization
failures. Actual electrical debounce and physical switches require device testing.
