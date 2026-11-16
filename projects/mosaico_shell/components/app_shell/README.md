# app_shell

480×480 GSP 1.5.1 container UI shared by device and native simulator. Device
manager owns storage/runtime; all UI callbacks only enqueue nonblocking requests.
The snapshot carries selected App ID/count, lifecycle page and data-erasure flag.
The legacy mirror-named fields refer to the current selected App. UI controller
state belongs to the GSP callback task, platform snapshots are synchronized copies.

Home has ＋ for USB installation instructions. Multiple installed apps use a next
selector. A 650ms stationary hold on the selected icon opens management and
suppresses the corresponding launch click. Movement outside the icon region
cancels the hold. Delete needs explicit confirmation; data erasure defaults off.
Install, manage, delete and deleting are real owner-controlled pages. The only
install source is the computer's official Iris RPC client, not a device app store.
The host fixture simulates page transitions; production storage tests separately
exercise real install/remove/reinstall, never claim fixture actions touch a board.

Streaming overlays a visible desktop button and retains bottom-edge swipe exit.
The optional touch_changed callback forwards press/release from every page so
the resident gravity service defers hardware rotation while a finger is down.
GSP retains display ownership throughout. Pointer observer is single-pointer;
physical multitouch/cancel behavior still needs hardware validation.

Create registers event/pointer callbacks and a 50ms refresh timer. Refresh changes
bindings on revision changes and checks hold timing each tick. On partial callback
registration, a non-NULL handle may remain on failure: retain it until dispatch
is quiesced. Destroy requires a live UI and quiesced dispatch; cleanup failure
retains context. Platform snapshot/clock/context must outlive UI. No file, network
or ELF operations occur in the render task.

Native cases normal, empty, start-fail, stop-fail, video and management verify
real pointer input and rendered screenshots. Hardware updates, USB transfers,
physical touch and power-loss checks require separate device evidence.
