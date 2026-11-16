# 相机版容器的 4 MiB 体积优化

2026-11-16，日本时间。当前结果：**正式构建已通过，BIN 与隔离试编译结果完全一致**。
核验记录见 [正式构建记录](camera-build-verified-20261116.md)。

## 测量结果

| 配置 | 固件字节数 | 约 MiB | 对 4 MiB 主程序分区 |
| --- | ---: | ---: | --- |
| 用户 19:12 本地正式构建，默认性能设置 | 4,324,208 | 4.124 | 超出 129,904 字节 |
| 隔离试链接：移除未使用的 GSP JPEG 解码模块 | 4,240,944 | 4.045 | 仍超出 46,640 字节 |
| 隔离试编译：再对指定控制/连接/存储组件使用 -Os | 4,135,920 | 3.944 | 剩余 58,384 字节（约 57 KiB） |

第三行比第一行节省 188,288 字节（约 184 KiB）。测量使用当前真实 S31 编译命令，
隔离重新编译 322 个对象，复制并更新所选静态库，重新链接、按原 esptool 参数生成镜像。
所有测量文件位于 `projects/light_camera/.codex-runs/size-probe/`；未覆盖正式构建的 ELF/BIN/MAP。
`result.json` 明确标记 `measurement_only: true`。试编译镜像不是已验收交付件，不用于刷机。

## 正式配置

`projects/mosaico_shell/cmake/compact_components.txt` 是唯一的组件清单，供隔离测量和正式
CMake 共用。`compact_container.cmake` 为这些组件追加 -Os，保留功能开关与安全检查。
主要为连接/认证、BLE 控制、USB 服务、文件系统、应用管理及相机模块配置代码。
显示、图像像素处理、硬件 JPEG/摄像头驱动、HTTP 帧接收、lwIP、DMA 和 GSP 渲染核心保留原设置。

当前相机/投屏通过 `platform_camera.c` / `platform_image.c` 使用硬件 JPEG，并向 GSP 提交
原始像素画布。现有场景不需要 GSP 的独立 JPEG 资源解码模块。
因此设置 `CONFIG_ESP_GSP_ENABLE_JPEG=n`，移除该模块及其软件解码依赖；硬件 JPEG 编解码服务保留。
隔离 ELF 的符号检查确认 `jpeg_decoder_process`、`jpeg_encoder_process` 均存在，
`gsp_codec_jpeg_provider` 未链接。照片尺寸/质量、滤镜与投屏分辨率未调整。
通用 GSP JPEG 资源能力不再提供，后续采用 JPEG 场景资源时必须重新评估此能力及固件容量。

`configure_container_profile.py` 只更新现有 `build/sdkconfig` 中这一项 GSP 开关，
不丢弃其他 SDK 配置；新构建由 sdkconfig.defaults 提供默认值。
现有分区表、不可变前缀、NVS、ui_apps、应用存储及用户数据均未调整。
相机 ELF/照片仍在独立应用存储；本次优化针对容器主程序。

运行正式流程：

```sh
bash projects/light_camera/tools/build_container_macos.command
```

可在单独分析构建中通过 `MOSAICO_SIZE_PROFILE=baseline` 还原原设置作对比；该基线会超出
当前分区，不应据此安装。不要把已有正式目录中的超限 BIN 误当成已优化的新产物。

## 验证与剩余工作

- 固定 SDK SHA `7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe`、S31 编译器及依赖版本未变。
- 测量镜像通过同一分区表的 app 容量检查，能放入 main_app 的 4 MiB。
  检查器会提示较小的 vibe_mode 装不下，容器本来就不应写入该保留固件分区。
- 拍照、滤镜、保存、照片下载、网络生命周期、原投屏及图像缓冲主机回归通过。
- 正式构建尝试 `20261116-194924-build-5354` 仍在 CMake 依赖管理器读取进程表时被执行环境拒绝。
  该结果中列出的 4,324,208 字节是之前的产物，不是优化后的新固件。
- 必须在允许完整构建的本地终端重跑正式脚本，以实际链接/BIN/分区检查结果确认体积。
- 剩余空间仅约 57 KiB，不代表后续音频等新能力也能直接装下。
- 尚未上板；需验收拍照/传图、投屏持续帧率、BLE 快门、系统网络、内存/时序与退出重开。
