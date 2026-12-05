# Mosaico Screen 0.1 (development prototype)

This implementation sends iPhone screen images directly to ESP-Mosaico over the
board's own Wi-Fi. It has passed an unsigned iPhoneOS device build with Xcode 27.2. It is
**not yet verified for end-to-end mirroring**. The signed app is now installed
and running on the intended iPhone 17 Pro (iOS 27.2.1).
The S31 firmware has passed its full build and has been installed on the intended
board; startup, health, AP and HTTP receiver readiness are verified in device logs.
No AirPlay, audio, remote input, cloud server, or computer relay is used.

| Setting | Value |
| --- | --- |
| Board hotspot | `Mosaico-Screen` |
| WPA2 password | `88888888` |
| Receiver | `http://192.168.4.1:8080` |
| Image | Baseline JPEG, 480 x 480 canvas, aspect fit with black borders |
| Initial target | 5 fps, JPEG quality 0.55; measured performance pending |
| Network peers | One associated Wi-Fi station |
| Frame limit | 262144 bytes |

## What exists

- `ios/MosaicoScreen.xcodeproj`: iOS 17+ application plus ReplayKit Broadcast
  Upload Extension. All capture/encoding/upload lives in the extension, so the
  containing application can suspend when the user opens another app.
- `receiver-overlay/`: application components and build settings that overlay the
  official Hello World template. The panel uses the BSP raw LCD API and hardware
  JPEG decoder, not a competing GSP/LVGL render task.
- `tools/prepare_receiver.py`: invokes the official `mosaico.py project init`
  before copying our source changes. It requires Python 3.10+ and refuses to
  overwrite an existing generated application.
- `tools/send_test_frame.py`: sends one test JPEG to a real receiver.
- `tests/`: portable JPEG guard tests and an Apple ImageIO RGB test-image generator.

The workspace was retrieved through the GitHub connector because shell DNS is
unavailable. It is a **source snapshot**, not a complete upstream Git clone.
The initial utils snapshot was partial. Complete pinned utils, BSP and ESP-IDF
source checkouts have since been downloaded. This is not yet an installed toolchain.
Sources reference these exact revisions:

- Vibe workspace: `d6aa4a8d3277b0c7ad3d38e54c403f2388814d1e`
- Utils: `be151ae047014e79a9c7ae0092dd203844499003`
- BSP: `5f88b91e1be055d1d3674364123b2779a1758377`
- ESP-IDF: `7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe`

## Prepare and build firmware

Current environment (2026-11-14): Xcode 27.2 is available at
`/Applications/Xcode.app`; `EkiCountDev` is no longer needed. Python 3.12.10 was installed successfully through the official macOS installer
and `python3.12` plus pip were verified. The agent shell still cannot resolve
GitHub. The official project initializer has now created `projects/iphone_screen`
and applied the receiver overlay. Complete pinned utils/BSP/IDF checkouts are
now present. The S31 compiler and IDF Python environment are installed, and
build doctor passes. The first real firmware build stopped at a missing touch
header dependency in our receiver; the component dependency and display-only
include have been corrected. Incremental build from the agent shell then stopped
because the component manager cannot query the OS process table. Run
`bash development/iphone-screen/tools/build_macos.sh` in the normal Mac Terminal
to verify the fix. Logs are saved under `.codex-runs/iphone-screen/build-*.log`.
No firmware success or flash is claimed. USB device nodes are visible, but board identity has
not been verified through the product CLI.

Python is now installed. Run the following from the Mac's normal Terminal
(outside the restricted agent shell) to download the remaining dependencies:

```sh
bash "$HOME/Documents/Codex/2026-11-13/new-chat-6/esp-mosaico-vibe/development/iphone-screen/tools/setup_macos.sh"
```

The script first checks Python and GitHub access, preserves source snapshots,
obtains complete pinned checkouts, installs tools inside this workspace's
`.tools`, initializes the application through the official template, and runs
build doctor/build. It does not flash a board or change global Git settings.
Setup output is saved in `.codex-runs/iphone-screen/setup-<timestamp>.log`.
The script uses certifi for TLS roots within its own session.
It needs working Internet access and disk space for the SDK/toolchain; firmware
build errors remain errors to resolve, not a promise of a successful build.
The script has passed shell syntax and missing-Python guard checks; its download,
SDK installation and firmware build stages are not yet exercised.


First restore network access and obtain complete checkouts of the pinned utils,
BSP and ESP-IDF, including their required submodules. Preserve this feature
folder if replacing the workspace snapshot. Install the S31 toolchain using
ESP-IDF's installation workflow. Verify the SDK checkout with `git rev-parse
HEAD`; a version number alone is insufficient.

From the workspace root with Python 3.10+:

```sh
python3 development/iphone-screen/tools/prepare_receiver.py
python3 submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py --project projects/iphone_screen doctor
python3 submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py --project projects/iphone_screen build
```

The application preserves the official template's partition CSV and retained
Vibe Mode configuration; it never implements an OTA writer. Use only the
workspace's `mosaico.py` device/update commands. Before installing anything,
follow the device-operations guide, identify the board, check firmware/layout
compatibility, and choose System Update through the documented workflow.
Do not run `idf.py flash` or erase flash directly.

The raw panel/JPEG/Wi-Fi path cannot be validated by the GSP scene simulator.
It needs real device testing. The blue square on a black screen is the initial
waiting indicator. Stop/disconnect currently leaves the last frame displayed.
A fatal DMA timeout disables future rendering until reboot, so DMA-owned memory
is never reused after a timeout.

## Build and install iPhone app

The UIKit connection interface avoids the SwiftUI macro-loader failure observed
in this execution environment. Full Xcode with an iPhoneOS SDK is required; Command Line Tools alone are not
sufficient. Open `ios/MosaicoScreen.xcodeproj`, select both targets' signing Team,
use a unique application bundle identifier, connect the iPhone and build/run.
The extension bundle identifier must be the app identifier plus `.broadcast`.
If needed, regenerate the project with your own settings:

```sh
python3 development/iphone-screen/tools/create_xcode_project.py --team YOUR_TEAM_ID --bundle-id YOUR_UNIQUE_BUNDLE_ID
```

The app uses manual Wi-Fi joining to avoid requiring the Hotspot Configuration
entitlement. No App Group, microphone entitlement, or server credentials are
needed. Signing/provisioning still depends on the Apple account and device;
this repository does not include an installable signed IPA.

On iPhone:

1. Join `Mosaico-Screen` with password `88888888`. Keep the connection when iOS
   reports that this Wi-Fi has no Internet.
2. Open Mosaico Screen, tap **Check board**, and allow Local Network access.
3. Tap the system broadcast picker and **Start Broadcast**.
4. Open another app; its screen is captured by ReplayKit where permitted.
5. Stop through the iOS recording indicator or Control Center. Audio samples are
   ignored; the microphone button is hidden.

A disconnected stream retries frames with a one-second cooldown and ends after
five consecutive failures. Rejoin the board Wi-Fi and start a new broadcast.
DRM/protected content is not guaranteed to appear. Concurrent cellular Internet
access while connected to the offline AP is not verified.

## Protocol and ownership

`GET /info` returns protocol 1, device name, canvas size, JPEG format and maximum
frame bytes. The app and extension both verify these fields before streaming.
`POST /frame` requires `Content-Type: image/jpeg` and a bounded Content-Length.
The server sends `200 displayed` **only after the frame's LCD DMA completes**.
There is one in-flight frame and no capture queue. Extra samples are discarded
before encoding; raw full-resolution video is never queued in the extension.

The receiver's single HTTP task owns the compressed and decoded frame buffers.
The LCD ISR only gives a semaphore; the task reuses its 8-line internal DMA
strip after completion. The decoder output is fixed to 480-square RGB565;
malformed/progressive/dimension-mismatched JPEGs are rejected before decoding.
The preflight is not a full JPEG parser; the hardware driver also validates input.

## Validation completed and remaining

Completed on this Mac:

- Full unsigned iPhoneOS Debug build of the app and Broadcast Upload Extension
  with Xcode 27.2: `BUILD SUCCEEDED`. Log: `.codex-runs/iphone-screen/ios-build.log`.

- Swift syntax parsing for all app/extension sources.
- Shared Swift configuration and broadcast-handler type checking against the
  available macOS SDK (ReplayKit deprecation warnings; this is not an iOS build).
- Xcode project/Info.plist property-list validation.
- Portable C JPEG guard tests with address/undefined sanitizers, including
  truncated data, progressive JPEG, wrong dimensions and 20000 random inputs.
- Actual 480-square baseline JPEG produced using Apple ImageIO passes the same
  C preflight; RGB test pattern is available for later board checks.

Not completed: iOS sign/install, simulator UI
validation, firmware installation, real JPEG hardware decode, RGB565 byte/color
order, LCD transfer timing, portrait/landscape orientation on iPhone, background
capture, Wi-Fi range, power, sustained fps/latency, and disconnect recovery.
No hardware or end-to-end success is claimed.

Run host checks (temporary output outside source):

```sh
clang -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I development/iphone-screen/receiver-overlay/components/app_receiver development/iphone-screen/tests/test_jpeg_frame.c -o /tmp/mosaico-test-jpeg
/tmp/mosaico-test-jpeg
swiftc -module-cache-path /tmp/mosaico-swift-cache development/iphone-screen/tests/make_test_frame.swift -o /tmp/mosaico-make-test-frame
/tmp/mosaico-make-test-frame /tmp/mosaico-rgb-test.jpg
/tmp/mosaico-test-jpeg /tmp/mosaico-rgb-test.jpg
```

## Latest firmware build (2026-11-14)

The incremental build completed with `IDF LOW-NOISE BUILD: OK`, exit 0, one
warning, target esp32s31. Main firmware is `projects/iphone_screen/build/iphone_screen.bin`
(1,142,736 bytes), with a nonempty ELF. Raw log:
`projects/iphone_screen/.codex-runs/idf-low-noise-build/20261114-135622-build-54956/raw.log`.
The warning is not treated as a failed build. No firmware has been installed yet.

Next, run `bash development/iphone-screen/tools/inspect_device_macos.sh` in normal
Terminal while the intended board is connected. This uses product CLI status,
discovery, claim and identity reads, logs results under `.codex-runs/iphone-screen`,
and refuses to force another project's ownership. It does not update firmware.
The product CLI may prepare its pinned host runtime in the user's Application
Support directory, which this agent's filesystem restrictions cannot create.
A device claim is required for live identity reads; the CLI must resolve a sole
available device or report a selection error. Firmware mode, partition compatibility
and identity must be verified before selecting recovery/update operations.

## Device identity established (2026-11-14)

`device-20261114-135847.log` records a live normal-mode handshake for device
`4553502d4952495301001c2904d08c56`, chip esp32s31, board esp-mosaico,
product esp-mosaico/v2, Recovery ABI 2, retained-test-2m-v2 layout, current app
fm92_1 version 1.0.6, boot ID 13925140310879955166. No crash was reported.
The intended project's Gateway claimed the board; no force/takeover was used.

`tools/install_receiver_macos.sh` is prepared under the feature directory for
execution in normal Terminal. It fixes the target ID, preserves status/log/crash
evidence, invokes the product CLI's System Update, then checks that the same
board returned with a new Boot ID and iphone_screen application. It replaces the
FM92.1 application. It is not yet executed or device-tested. Failure stops the
script without retrying writes; inspect the saved update operation before retrying.
The agent cannot open the Gateway's user-state lock files in Application Support,
so this operation requires the normal Terminal, as did compilation.

## Firmware installation verified (2026-11-14)

Install evidence: `.codex-runs/iphone-screen/install-20261114-140119/`.
System Update operation `05debc42-7581-412b-b1a6-242e5b68a922` succeeded and
reported healthy/validated. The same device returned from Vibe Mode to normal,
project iphone_screen, with Boot ID 3748642409088687692. Bootloader and partition
hashes remain the same. Device logs confirm the AP DHCP service at 192.168.4.1
and `Ready: SSID=Mosaico-Screen http://192.168.4.1:8080`.
This establishes receiver startup, not successful JPEG reception or screen mirroring.

The iOS project is now open in Xcode. Its destination list currently shows no
connected iPhone. Next action: connect and unlock the intended iPhone, complete
its Trust prompt if shown, then configure signing/install the app. First received
JPEG, colors/orientation, background screen capture and sustained latency remain
unverified. Do not repeat firmware installation just to connect the phone.

## iPhone startup verified (2026-11-14)

Both targets have development signing configured through the user's Personal
Team. After device trust and Developer Mode setup, the first launch exposed an
iOS 27 SDK lifecycle assertion: UIScene is mandatory. The application now uses
AppDelegate scene configuration plus SceneDelegate-owned UIWindow, with a matching
UIApplicationSceneManifest. The generator was updated without regenerating or
overwriting the user's configured signing project. The fixed source passed an
unsigned iPhoneOS build (`.codex-runs/iphone-screen/ios-scene-build.log`), then
Xcode installed and ran the signed app on the iPhone, PID 685. The previous
lifecycle crash is absent in the new run. End-to-end capture/transmission/display
is still pending user screen-sharing consent and board hotspot connection.

Next phone actions: join Mosaico-Screen (88888888), open Mosaico Screen, tap
Check board and allow Local Network, then use the broadcast button and Start
Broadcast. If no image appears, preserve the exact phone error and the board's
receiver logs rather than reinstalling either side automatically.

## 板载按钮切换画面大小

使用 AI 按钮短按，循环切换「完整显示 → 1.5 倍放大 → 铺满屏幕」。
完整显示保留所有内容；放大与铺满采用居中裁剪，不拉伸变形。
切换在下一张画面生效，正常约 0.2–1 秒；无需重新开始广播。
模式在开发板重启后恢复完整显示。不要按 RESET 或长按启动模式按钮。
需同时更新手机 App 和开发板固件；旧版 App 不处理缩放响应头。

颜色修正：固定版本 IDF 的 JPEG RGB 输出已经采用 RGB565 大端字节序，
直接复制到 LCD DMA 缓冲区；不再重复交换高低字节。等待蓝点也使用同一格式。

刷新优化：iPhone 发送上限从 5 fps 提高到 30 fps，JPEG 质量从 0.55 调整为
0.45。仍只保留一帧在途，接收端显示完成才发送下一帧；实际帧率取决于
编码、无线传输与屏幕刷新耗时。此优化只需更新 App，旧固件兼容。

## 流畅模式（接收与显示并行）

新版固件通过 stream_edge=240 协商 240×240 传输，手机 JPEG 质量 0.22，
板上放大至 480×480。按钮缩放保持可用。接收立即回复 queued，后台渲染，
仅保留最新待显示帧；三块固定 JPEG 缓冲区不随帧数增长。
需要同时更新 App 和固件，旧 App 不识别 queued。
App 的 Actual display 为两次读取实际显示完成计数的差分帧率，
Decode + LCD 为最近一帧的解码与刷屏耗时；留在 App 并持续投屏可观察。
发送确认帧率不等于实际显示帧率，不可混用作为 30 fps 验收。

性能调查与对照案例见 [投屏性能调查](iphone-screen-performance.md)。
下一版本采用单次整帧 LCD 提交，移除应用层 60 次逐条等待，增加持续运动测试
以及 JPEG/放大/LCD 分段时间。硬件时钟与色序保持不变，验收须重新实测。

## 合格刷新基线上的画质调整

用户已确认整帧提交版本刷新合格，相机和按钮缩放正常。保留该固件，
240×240 传输、30 fps 发送上限和最新帧队列不变；仅把手机 JPEG 质量从
0.22 提高至 0.50，改善压缩色块和轮廓。画质系数不是百分比，不能线性
换算文件大小；无线带宽开销增加，实际帧率是否保持需同一运动测试确认。
此调整只更新 App，无需刷固件。分辨率造成的细节损失仍然存在。

## 实验性蓝牙快门

通过 update_shutter_macos.sh 构建并验证 BLE 配置后更新固件；不改分区。
当前合格投屏固件保留在 .codex-runs/iphone-screen/stable-before-ble。
首次在 iPhone「设置 → 蓝牙」中配对 Mosaico-Shutter，无需输入 Wi-Fi 密码；
Wi-Fi 继续连接 Mosaico-Screen。手机打开系统相机的拍照模式，AI 单击缩放，
AI 双击发送一次音量＋快门。相机外可能调节音量，不能确认照片是否已保存。
不要通过 Device Hub 连接查看相机，否则会造成相机预览黑屏。
蓝牙和热点共享无线电，需测试拍照、连续投屏帧率和断线重连，尚未验收。
重复配对不会自动擦除既有绑定；配对异常需保留日志另行排查。

蓝牙首轮构建在 SDK NimBLE NVS 配对排序代码处报数组边界错误，未执行安装。
已恢复 SDK 默认的 CONFIG_BT_NIMBLE_MAX_BONDS=3，仍只允许一条连接；
出错编译单元已按默认值用原编译选项验证通过。完整重新构建仍需普通终端运行。

第一档放大改为取景区域优先：保留 1.5× 比例，将垂直溢出的 85% 分配给
下方裁剪、15% 分配给上方裁剪。相对原居中裁剪，显示窗口向手机画面上方
移动；完整显示/铺满档不变。横屏无垂直溢出时保持居中。
该规则基于竖屏相机界面布局，不自动识别所有相机模式的取景框，需实机确认。
仅更新手机 App，JPEG 质量、分辨率和帧率设置不变。

## 中文界面与 C 图标

采用用户确认的「分享屏幕」首页和独立工具页，C 图标为黑底、白色方块与圆环
以斜线连接。App 名称与本地网络权限说明改为中文。首页优先提供系统广播
入口、真实设备就绪状态、连接说明及板上操作；密码、蓝牙配对指南、实测
性能和运动测试放到工具页。广播按钮继续由 ReplayKit 系统控件处理，
不绕过系统确认。工具页退出时停止运动测试。此次无需更新板端固件。
