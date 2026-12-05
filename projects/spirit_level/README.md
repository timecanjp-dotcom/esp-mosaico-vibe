# 水平仪

ESP-Mosaico 480×480 容器独立 App。将开发板平放时查看左右和前后倾角；竖放时点「切换模式」，查看最近板边的倾斜及屏面偏离垂直的角度。平放时气泡随读数移动，两轴都在 ±0.5° 内时气泡为绿色，偏离时为白色。竖放时，取景器式中线按侧边倾角绕固定中心转动，屏面偏离单独显示为数字。垂直模式下，侧边倾斜在 ±0.5° 内时三段参照线变绿。两轴偏差均在 ±0.5° 内且读数稳定时显示「已水平」或「已垂直」。

指示变绿时，板载扬声器播放一次短提示音。角度离开 ±1° 后再次对正会重新提示。声音需要支持 `alignment_chime` 的容器。

将板放在参考面上，点「归零校准」并保持静止。水平和垂直模式各自保留一组参考，切换模式仍可使用。退出后重新打开恢复绝对读数。左上角返回和底部上滑沿用容器交互，物理按键沿用容器行为。

## 构建与预览

从工作区根目录执行以下命令。需要已配置的 ESP32-S31 工具链、项目固定的 ESP-IDF 和 GSPC 0.6.1。

```sh
.tools/host-python/bin/python projects/spirit_level/tools/build_app.py --output projects/spirit_level/dist/6 --version 6
MOSAICO_LEVEL_SIM_POSE=tilted bash projects/light_camera/tools/env_macos.sh python mosaico.py project sim --project projects/spirit_level --interactive
```

预览默认模拟平放。`tilted` 会在打开后改变姿态，也可选择 `upright` 或 `missing` 测试竖放和传感器不可用。`upright-tilted` 模拟竖放后产生侧边倾斜和屏面偏离，`upright-face-tilted` 单独模拟屏面前后偏离。

安装源包由 `dist/6/manifest.json` 和 `dist/6/app.elf` 组成；发布新版本时另选目录并传入 `--version`。水平仪需要提供 `platform.acceleration` 和独立场景服务的容器。旧容器会拒绝启动。

配套的提示音容器使用原 5 MiB 应用布局。`dist/container-tone-5m/container-tone-5m.irisfw` 包含容器镜像和与实板匹配的分区表，可通过 Mosaico CLI 更新。App 安装包和容器更新包分别交付。
