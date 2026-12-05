# ESP-Mosaico Vibe

[简体中文](README_CN.md)

A get-started workspace for developing ESP-Mosaico applications with an AI coding
agent. The repository supplies the CLI entry, workspace settings, pinned
submodules, documentation and Agent guidance. Applications are created on demand.

## Create an application

This workspace requires **Python 3.10+** and **Git 2.28+**. Firmware builds use ESP-IDF `master`
at **`7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe`** for `esp32s31`.
Creation does not require ESP-IDF, a board, BSP or the game engine.
Use `python3` in the commands below if your system has no `python` command.

```sh
git submodule update --init submodule/esp-mosaico-utils
python mosaico.py project init my_app
```

This creates `projects/my_app` from the utils-owned Hello World template without
changing the default project. Each app gets an independent Git repository and
quality-check configuration. `--dry-run` writes nothing; existing targets are
never overwritten. See [project creation](docs/project-init.md).

Use **Vibe Mode** for device installation and maintenance, and **ROM Download Mode**
for low-level flashing. See [device modes](docs/device-modes.md) for their purposes,
buttons and commands.

## Preview and install

```sh
# Activate the pinned ESP-IDF environment and build the generated application.
python submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py --project projects/my_app doctor
python submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py --project projects/my_app build
python mosaico.py project sim --project projects/my_app --interactive
```

GSP preview uses the same portable C UI and GSP 1.5.1 scene as the device.
After design confirmation, find and fix UI rendering and interaction problems
in the simulator first, then validate on hardware; see [the workflow](docs/project-init.md).
For the first installation on a blank or unverified board, run `python mosaico.py recover`,
then `python mosaico.py iris system-update --project projects/my_app`.
Use `iris app-update` only for code changes with the same complete partition table
and resources. Device operations always go through the product CLI.

## Build TileRelay firmware

Install Git, Python 3.10+, CMake, and Ninja and put them on your PATH. Run the
following commands in Bash from an empty working directory. On macOS, if
Python reports a certificate verification error, use the system CA bundle by
setting `SSL_CERT_FILE=/etc/ssl/cert.pem` and
`REQUESTS_CA_BUNDLE=/etc/ssl/cert.pem` in the build shell.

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

A successful build writes `projects/mosaico_shell/build/mosaico_shell.bin`.
The build downloads the pinned GSP compiler and Espressif Registry components.
This builds the default ESP32-S31 firmware.

### Build the six-app preinstalled firmware

With the same ESP-IDF environment active, run this from the repository root.
Use a new output directory for each build.

```bash
bash development/app-container/tools/build_bundled_firmware.sh "$PWD/build-six-apps"
```

The script compiles Hourglass, Light Camera, Mirror, Motion Camera, Online
Radio, and Voice Recorder from source. It writes `build-six-apps/TileRelay-Board-Apps.zip`
and `build-six-apps/firmware/mosaico_shell.bin`. The firmware uses the standard
4 MiB application partition. See [first-boot installation](projects/mosaico_shell/components/app_storage/README.md).

## Workspace ownership

| Repository | Maintains |
| --- | --- |
| This workspace | Entry, configuration, Agent workflows, consumer integration checks |
| [utils](https://github.com/esp-mosaico/esp-mosaico-utils) | CLI, Vibe Mode firmware, shared application components and Hello World template |
| [BSP](https://github.com/esp-mosaico/esp-mosaico-bsp) | Product board support and peripheral examples |
| [Raylib Lite Engine](https://github.com/espressif2022/raylib-lite-engine) | Game runtime, complete reference games, Board adapters and Host simulator |

Prefer Raylib Lite Engine for games, create a blank game or an engine example, and validate
visuals and gameplay in its simulator first; see the [game entry](docs/game-development.md).
Initialize the engine only when developing games. Hello World and blank games use
relative references: move or clone the whole workspace, initialize its pinned
dependencies and rebuild. Single-application export and old workspace path
compatibility are outside this layout. See [migration notes](docs/workspace-migration.md).

Shared [Espressif MCP configuration](docs/mcp-servers.md) connects Codex, Claude Code
and Cursor to ESP Pilot and the ESP Component Registry.

Start with the [documentation index](docs/README.md). Agents follow [AGENTS.md](AGENTS.md)
and the [skill index](.agents/skills/README.md). For ongoing observation,
`python mosaico.py iris run --project projects/my_app` prints the Gateway Web
workbench URL; see the [Gateway guide](docs/project-gateway.md).

## Source

This workspace extends the [ESP-Mosaico Vibe upstream](https://github.com/esp-mosaico/esp-mosaico-vibe) with TileRelay and its device and phone apps. Clone with `--recurse-submodules` to fetch the pinned utilities and game engine. The board support package is included under `submodule/esp-mosaico-bsp` with its license. The local Vibe Mode touch-driver compatibility patch can be applied with `git -C submodule/esp-mosaico-utils apply ../../development/dependencies/utils-touch-report-validity.patch` when rebuilding Vibe Mode.
