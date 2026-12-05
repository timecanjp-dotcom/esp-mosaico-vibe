# ESP-Mosaico Vibe

[English](README.md)

使用 AI 编程 Agent 开发 ESP-Mosaico 应用的入门工作区。仓库提供 CLI 入口、
工作区配置、固定版本子模块、文档和 Agent 指引。

## 创建应用

本工作区要求 **Python 3.10+** 和 **Git 2.28+**。固件构建固定使用 ESP-IDF `master` 的
**`7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe`** 提交，目标为 `esp32s31`。
创建应用不需要 ESP-IDF、开发板、BSP 或游戏引擎。
系统没有 `python` 命令时，下文使用 `python3`。

```sh
git submodule update --init submodule/esp-mosaico-utils
python mosaico.py project init my_app
```

命令从 utils 维护的 Hello World 模板生成 `projects/my_app`，不修改默认工程，
并初始化独立 Git 仓库和质量检查配置。
`--dry-run` 不写文件，已有目标不会被覆盖。详见[工程创建](docs/project-init_CN.md)。

设备安装与维护使用 **Vibe Mode**；底层烧录使用 **ROM Download Mode**。
两者的用途、按键和命令见[设备模式](docs/device-modes_CN.md)。

## 预览和安装

```sh
# 激活固定提交的 ESP-IDF 环境，构建刚创建的应用。
python submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py --project projects/my_app doctor
python submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py --project projects/my_app build
python mosaico.py project sim --project projects/my_app --interactive
```

GSP 预览与设备使用相同的可移植 C UI 和 GSP 1.5.1 场景。
设计确认后，先在仿真器中发现并修复 UI 显示和交互问题，再做真机验证，
详见[开发流程](docs/project-init_CN.md)。
空白或未验证设备首次安装时，先执行 `python mosaico.py recover`，再执行
`python mosaico.py iris system-update --project projects/my_app`。
只有完整分区表和资源一致的代码更新才使用 `iris app-update`。
设备操作统一经过产品 CLI。

## 构建拼格台固件

先安装 Git、Python 3.10+、CMake 和 Ninja，并确保终端能运行这些命令。
在一个空目录中用 Bash 执行以下步骤。macOS 上如果 Python 下载时报证书验证错误，
在当前构建终端中将 `SSL_CERT_FILE` 和 `REQUESTS_CA_BUNDLE` 都设置为
`/etc/ssl/cert.pem`，使用系统 CA 证书。

```bash
git clone --branch tilerelay --single-branch https://github.com/timecanjp-dotcom/esp-mosaico-vibe.git
git -C esp-mosaico-vibe submodule update --init submodule/esp-mosaico-utils

git init esp-idf
git -C esp-idf remote add origin https://github.com/espressif/esp-idf.git
git -C esp-idf fetch --depth=1 origin 7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe
git -C esp-idf checkout --detach FETCH_HEAD
git -C esp-idf submodule update --init --recursive --depth=1 --jobs 8

export IDF_TOOLS_PATH="$PWD/.esp-idf-tools"
./esp-idf/install.sh esp32s31
. ./esp-idf/export.sh

cd esp-mosaico-vibe
helper=submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py
python3 "$helper" --project projects/mosaico_shell doctor
python3 "$helper" --project projects/mosaico_shell build
```

构建成功后，固件位于 `projects/mosaico_shell/build/mosaico_shell.bin`。
构建过程会下载固定版本的 GSP 编译器和 Espressif 组件仓库依赖。
以上步骤生成默认的 ESP32-S31 固件。

### 构建六应用预装固件

保持上面激活的 ESP-IDF 环境，在仓库根目录运行。每次构建使用新的输出目录。

```bash
bash development/app-container/tools/build_bundled_firmware.sh "$PWD/build-six-apps"
```

脚本从源码编译像素沙漏、光影相机、映屏、感应相机、在线收音机和录音机，
生成 `build-six-apps/TileRelay-Board-Apps.zip` 和
`build-six-apps/firmware/mosaico_shell.bin`。固件沿用 4 MiB 应用分区。
应用在设备首次启动时写入存储，详见[存储组件说明](projects/mosaico_shell/components/app_storage/README.md)。

## 工作区职责

| 仓库 | 维护内容 |
| --- | --- |
| 本工作区 | 入口、配置、Agent 工作流、消费者集成验证 |
| [utils](https://github.com/esp-mosaico/esp-mosaico-utils) | CLI、Vibe Mode 固件、公共应用组件、Hello World 模板 |
| [BSP](https://github.com/esp-mosaico/esp-mosaico-bsp) | 产品板级支持和外设示例 |
| [Raylib Lite Engine](https://github.com/espressif2022/raylib-lite-engine) | 游戏运行时、完整参考游戏、Board 适配器和 Host 模拟器 |

游戏优先使用 Raylib Lite Engine，从空白模板或引擎示例创建，先在仿真器中验证
画面和玩法，见[游戏入口](docs/game-development_CN.md)；
仅开发游戏时初始化引擎。Hello World 与空白游戏使用相对引用：移动或重新克隆整个工作区，
初始化固定依赖后重新构建。此布局不提供单应用独立导出或旧工作区路径兼容，
见[迁移说明](docs/workspace-migration_CN.md)。

共享的 [Espressif MCP 配置](docs/mcp-servers_CN.md) 为 Codex、Claude Code 和 Cursor
接入 ESP Pilot 与 ESP Component Registry。

从[文档索引](docs/README_CN.md)开始。Agent 遵循 [AGENTS.md](AGENTS.md) 和
[技能索引](.agents/skills/README.md)。持续观察时，运行
`python mosaico.py iris run --project projects/my_app`，打开输出的 Gateway Web
工作台地址；详见 [Gateway 指南](docs/project-gateway_CN.md)。

## 源码来源

此工作区基于 [ESP-Mosaico Vibe 上游](https://github.com/esp-mosaico/esp-mosaico-vibe)，包含拼格台、设备应用和手机端源码。克隆时可加 `--recurse-submodules` 获取固定版本的工具和游戏引擎。板级支持包及许可随仓库收录在 `submodule/esp-mosaico-bsp`。如需重新编译 Vibe Mode，可用 `git -C submodule/esp-mosaico-utils apply ../../development/dependencies/utils-touch-report-validity.patch` 应用触控驱动兼容性补丁。
