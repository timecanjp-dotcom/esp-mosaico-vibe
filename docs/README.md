# ESP-Mosaico workspace documentation

[简体中文](README_CN.md)

- [Device modes: Vibe Mode and ROM Download Mode](device-modes.md)
- [Project creation and selection](project-init.md)
- [Espressif MCP services for coding agents](mcp-servers.md)
- [CLI and device operations](mosaico-cli.md)
- [Gateways and device ownership](project-gateway.md)
- [Game creation and simulation](game-development.md)
- [Workspace, dependency and 0.2 migration](workspace-migration.md)

Public implementations, APIs and protocol documentation are maintained by their
owning repositories:

- [Utils component boundaries](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/docs/component-boundaries.md)
- [Public application interfaces](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/mosaico-tools/docs/application-integration.md)
- [Hello World template](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/mosaico-tools/templates/hello_world/README.md)
- [GSP preview](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/mosaico-tools/tools/gsp-sim/README.md)
- [Vibe Mode firmware](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/esp-mosaico-vibe-mode/firmware/vibe-mode/README.md)
- [BSP examples](https://github.com/esp-mosaico/esp-mosaico-bsp/blob/master/README.md#examples)
- [Game engine](https://github.com/espressif2022/raylib-lite-engine/blob/main/README.md)

- [Ideas file releases](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/mosaico-tools/docs/ideas-file-release/README.zh-CN.md)
- [Gateway storage and evidence](https://github.com/esp-mosaico/esp-mosaico-utils/blob/main/ESP-Iris/components/esp_iris/tools/README.md#runtime-and-storage-model)
- [BSP expansion modules: ToF, thermal camera, matrix LED and EEPROM provisioning](https://github.com/esp-mosaico/esp-mosaico-bsp/blob/master/README.md#expansion-modules-and-provisioning)

Repository links open their home pages; documentation links follow their default
branches. To read the workspace's dependency versions locally, initialize the
corresponding dependencies under `submodule/`.

## iPhone screen prototype

See [Mosaico Screen implementation and validation status](iphone-screen.md) for the app + board-hotspot prototype. Hardware validation is pending.

- [应用容器 V1 设计草案](application-container.md)
- [Local container App development standard: current requirements and capability limits](container-app-standard.md)
- [本地 Codex 继续开发交接](CODEX_CONTINUE.md)
- [方屏容器界面小样说明](container-ui-baseline.md)

- [光影相机（仅拍照容器 App）](light-camera.md)
- [光影相机：传到手机](light-camera-phone-transfer.md)

- [相机版容器体积优化](container-size-optimization.md)

- [相机配套容器正式构建记录](camera-build-verified-20261116.md)

- [相机配套容器升级与 App 安装](light-camera-deployment.md)
- [摄像头启动、桌面网格与独立图标修正](camera-preview-desktop-fixes.md)
