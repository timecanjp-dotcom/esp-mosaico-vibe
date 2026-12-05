# 光影相机 · 容器独立 App

当前交付 **V16**：原生 VGA 采集，480×480 预览/照片输出；修复退出重开时大块帧缓冲申请失败。
剩余张数位于“回看”上方，滤镜名位于“滤镜”上方，居中对齐并放入深色底栏。
预览不再重复遍历文件系统统计空间；进入/拍照后更新估算，保存仍实时检查空间。
相机退出释放界面、图像缓冲和 ELF；布局、字体、交互随相机包更新。
本轮 VGA 驱动需要配套宿主；本次排版只更新独立包。当前行为与验收见
[新版说明](../../docs/light-camera-controls.md)。以下为历史构建记录。


按 `docs/container-app-standard.md` V1 实现的**仅拍照版**。无录像模式、录像编码或视频写入接口。

- 左侧摄像头模块：复用 BSP 的 OV3640 / SC101IOT 驱动，发现失败时显示中文提示，可按快门重试。
- 实时取景：UYVY 中央裁为正方形、缩放至 480×480，再应用滤镜。
- 滤镜依次为原色、富士 CC、莱卡经典黑白；普通黑白、冷色和复古已移除。屏幕与照片使用同一份处理后像素。
- 实体按钮：单击拍照，双击切换下一个滤镜；同批单击/双击以双击优先，避免误拍。
- 触摸：拍照、前后滤镜切换；保留桌面按钮与系统底部上滑退出。
- 照片：480×480 JPEG，质量参数 80。单张编码缓冲上限 256 KiB。
- 保存路径由容器限定为 `/apps/light_camera/data/IMG_00000001.jpg` 等，不允许 App 传任意路径。
- 先写 `.jpg.part`、同步、关闭，再重命名发布；失败保留临时文件，不显示“已保存”，不覆盖旧照片。
- 始终预留至少 512 KiB 空间；空间不足拒绝拍照，不自动删除照片、其他 App 或用户数据。
- 更新保留照片；卸载沿用容器默认保留数据的规则。

本版支持取景、滤镜、按键快门、保存、回看和确认删除当前照片，以及二维码原图下载和系统 Wi-Fi 复用；尚未实现上次滤镜持久化。
V23的删除、亮度设置与验证边界见[本轮说明](../../docs/camera-display-controls.md)。
操作与验收边界见 [传到手机](../../docs/light-camera-phone-transfer.md)。
预览轮询上限约 10 次/秒，**不代表已测得的 LCD 帧率**。成片方向、颜色及实际性能需四方向实板验收。

## 当前验证状态（2026-11-16，日本时间）

| 层级 | 结果 |
| --- | --- |
| ESP-IDF | 已核对 SHA `7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe`，目标 esp32s31，doctor 通过 |
| 独立 App | `dist/3/app.elf` 完整链接通过，32 位小端 RISC-V，`--no-undefined`，manifest 已生成实际大小和 SHA-256 |
| 核心逻辑 | ASan/UBSan：ABI 拒绝、滤镜、单/双击、触摸动作、保存失败、空间不足、退出重试、连续重开通过 |
| 容器摄像头服务 | 真生产源码配显式硬件替身：帧所有权、双显示缓冲、退出栅栏、部分启动失败、文件落盘/发布、不覆盖、失败归还重试通过 |
| 原有功能回归 | 图像缓冲、投屏 App、运行时/文件加载器/导航相关检查通过 |
| 原生 UI | GSP 1.5.1 / GSPC 0.6.1 的 C 后端编译通过；stdio 静态渲染已目视检查中文和布局 |
| 完整交互仿真 | 尚未完成：当前执行环境禁止 TCP 和 Unix socket 绑定，原生 C 后端连接无法启动 |
| 完整容器固件 | 尚未编译成功：依赖已补齐，离线解算通过；当前被依赖管理器的 macOS 进程表读取权限阻塞 |
| 安装与实拍 | 尚未执行；不能将以上主机测试或模拟帧称为实拍通过 |

GitHub 直接克隆遇到域名解析失败，因此本次复用了同一 GitHub 仓库的本机副本，并保留其本地容器扩展。
旧工程未被修改；当前工程位于此 README 所在的新工作目录。

## 构建与检查

从工作区根目录运行：

```sh
python3 projects/light_camera/tools/run_checks.py
# 已发布版本不可覆盖；当前交付版本为 v3，如需重新发布请选择递增版本。
python3 projects/light_camera/tools/build_app.py --version 4

# 校验官方依赖归档并离线解算；完整构建需本地终端允许读取进程表。
bash projects/light_camera/tools/build_container_macos.command

# 真实共享 C 逻辑 + 合成摄像头；模拟器照片不是真实摄像头证据。
bash projects/light_camera/tools/preview_macos.command
```

`env_macos.sh` 使用本机既有编译器/Python/GSP，并选择当前可写 SDK 副本。
迁移到其他机器时需恢复固定版本 ESP-IDF 和依赖，可通过 `IDF_PATH`、`IDF_TOOLS_PATH` 指定；不要改用相似芯片或最新版 SDK。

## 安装边界

旧容器没有 `mosaico_media_v1` 服务，本 App 会在 ABI 检查时拒绝启动。
**必须先完成新容器的完整构建、模拟器交互检查及兼容性检查，再通过项目规定的 mosaico.py 流程升级容器。**
分区表未修改；不能替换为 BSP 拍照示例的分区或把其独占固件当作本 App 安装。

容器升级验证通过后，解压交付 ZIP，再安装其中含 `manifest.json` 和 `app.elf` 的文件夹：

```sh
development/app-container/tools/manage_apps_macos.command install projects/light_camera/dist/3
```

ZIP 仅用于传输，不是新的容器包格式；没有伪装成 `.mosaicoapp`。本工程的 CMake 不产生独占固件，
不要对 `projects/light_camera` 执行 `iris system-update`。安装 App 与升级 `projects/mosaico_shell` 是两个流程。

## 工程职责与资源

- `main/container_main.c`：只验证宿主接口、发布 ABI 2 描述符，组合生命周期。
- `components/app_camera/app_camera.c`：拍照状态、滤镜选择、快门仲裁、错误反馈；有界 `poll`。
- `components/app_camera/camera_filter.c`：可移植 RGB565 滤镜，无分配、无驱动依赖。
- `components/app_camera/host/`：macOS 原生模拟适配器，复用相同控制器/滤镜及容器场景，ImageIO 编码模拟照片。
- `development/app-container/sdk/mosaico_media_v1.h`：可选摄像头/照片服务，挂到设备服务 ABI 1 的尾部；旧字段布局不变。
- `projects/mosaico_shell/components/app_platform/platform_camera.c`：容器持有摄像头、JPEG 引擎、显示缓冲和文件；不把硬件回调传入 ELF。
- `projects/mosaico_shell/components/app_shell/`：容器持有 UI 场景和按钮回调；事件转为动作位图，App 决定其含义。

所有服务及 App 回调在容器所有者任务执行。摄像头每次 dequeue 最多等待 30 ms；初始化发现及 JPEG 编码
仍可能等待驱动规定的超时，需实板核对响应时间。照片同步写入不等于已验证掉电原子性。
取景复用缓冲；仅拍照时申请并复用 JPEG 输入/输出。约需 2.23 MiB 图像工作缓冲，加上传感器捕获缓冲、
驱动和 UI 开销；实际余量需实板测量。停止时先排空显示/DMA、归还帧，再销毁摄像头/JPEG，BUSY 保留上下文重试。
App 不直接驱动 LCD、旋转面板、操作 NAND 或链接 ESP-IDF/FreeRTOS/libc 私有符号。

## 系统 Wi-Fi 集成更新（2026-11-16，日本时间）

直接复用桌面“设置 → Wi-Fi”的连接，点击传图即可显示局域网二维码。
没有系统连接或传输中断线时申请临时热点；退出仅归还本 App 的热点与 HTTP 资源，
不关闭系统 Wi-Fi、不清除已保存配置。网页改为提示去桌面配网。

当前仍使用独立 App V3 包，媒体 ABI 与其调用顺序兼容；本轮更改位于配套宿主。
官方摄像头依赖已取得并记录 SHA-256，41 项离线依赖解算通过。
完整固件构建已由用户在本地终端完成，容器升级及相机 V3 安装也已通过回读检查。
主机测试及原生后端编译通过；实拍与手机实传仍待验收。
详细操作、日志和待验收项见 [传到手机](../../docs/light-camera-phone-transfer.md)。

## 4 MiB 容器体积优化

默认容器已在用户本地完成编译/链接，但 4,324,208 字节超过分区。
已接入保留功能的体积配置；隔离重编译/链接测得 4,135,920 字节，剩余约 57 KiB。
正式构建已确认相同大小和摘要，见下方记录。
隔离测量不等于正式构建、安装或性能验收，详见 [体积报告](../../docs/container-size-optimization.md)。

## 正式构建已通过（2026-11-16 19:53，日本时间）

本地正式构建 20261116-195348-build-6042 退出码为 0；固件 4,135,920 字节，
在 4 MiB main_app 内剩余 58,384 字节，与隔离测量的大小及 SHA-256 完全一致。
布局检查通过；3 项日志警告。已保留本次 BIN/ELF/配置/分区表及原始日志的独立副本。
已安装到开发板，拍照和手机传图仍需实板验收。

## 历史上板交付脚本（不用于新版本）

以下为旧构建的历史记录，不再用该脚本部署当前改动。
当前 V7 翻折方向、四滤镜及回看功能、验证与保留规则见 [新版说明](../../docs/light-camera-controls.md)。

正式构建通过后，运行 tools/deploy_camera_macos.command 可在具有设备访问权限的本地终端
升级已审核容器并安装/激活相机 V3。--check-only 只校验本机文件。
脚本验证实时身份、相同完整分区表及空闲所有权，保留原投屏和系统 Wi-Fi 标志；
结果未知或布局不同就停止，不强制交接或重迁移。
20261116-202025-523626 部署成功：容器 healthy，相机 V3、原投屏 V1、
原布局及 bootloader 摘要和系统 Wi-Fi 配置状态检查通过。桌面截图已确认相机入口。
当前环境无法访问共享登记表，以上设备操作由用户在本地终端执行。
