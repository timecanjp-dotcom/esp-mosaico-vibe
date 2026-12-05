# 独立应用容器开发状态

这是开发中的容器底座和独立应用包原型，不是可交付的启动器。
现有 iphone_screen 工程保留；第一次临时加载验证后已恢复原投屏固件，并核对了板卡身份和固件摘要。

已实现：
- sdk/mosaico_app.h：最小版本化宿主函数表 ABI。
- apps/probe_a、probe_b：独立源码，各自编译为真实 RV32 ELF。
- tools/build_probes.py：使用当前固定工具链单独构建 A1、A2、B1，生成摘要清单。
- tools/package_store.py：电脑端不可变版本与每应用活动指针原型；不是设备安装命令。
- tests/test_preservation.py：升级 A 保留容器/B/用户数据，坏包拒绝，重复版本拒绝。
- projects/mosaico_shell：由官方 project init 创建，加入固定 elf_loader 2.1.0。
  当前 main 只执行 A1→B1→A2→B1 加载证明；没有生产首页，不得部署替换可用固件。

电脑端三个保留性测试和两个模拟设备流程测试已通过，三份 ELF 各 1844 字节（含符号）。
板端完整编译通过。首次真实加载因工具链默认链接脚本产生巨大地址间隙而失败，
已去掉裸机 specs，并添加 ELF 地址跨度检查；修正后的真实加载仍待验证。
断电原子性与资源隔离尚未验证。宿主 ABI 原型
只支持同步 probe，不是投屏 App 的完整接口；迁移需要扩展可停止任务/回调协议。
存储格式未绑定物理 Flash/NAND，未更改任何实际分区。

下一步：在普通终端重新构建修正后的原型，跑硬件加载证明后，
再实现方屏首页与持久包目录、迁移投屏业务代码。
不把编译在宿主里的投屏服务包装成一个空入口冒充独立应用。

仅构建（不会刷机）：

bash development/app-container/tools/build_container_macos.sh

该命令会使用官方构建流程解析固定依赖，需要网络。完整 UI 与投屏迁移前，
不要调用该原型的 system-update。已有可用投屏固件继续位于 projects/iphone_screen。

2026-11-14：普通终端已完成原型全量构建，elf_loader 2.1.0 与固定 SDK 编译通过，
PSRAM 加载启用且 PMP IDRAM 分离保留。尚未证明板端 ELF 能运行。

硬件验证脚本 test_loader_macos.sh 会先保存当前投屏更新包、日志和崩溃记录，
确认同一板卡、空闲操作、相同分区表，复用当前项目网关临时运行加载原型。
已知成功且空闲后恢复原包，并校验固件摘要与身份。未知操作结果会停止，
不可盲目重跑。临时原型无首页，期间投屏会中断。此验证不是正式容器安装。

第二次验证在启动后回到 Vibe Mode；20261114-201910 恢复记录已确认原
iphone_screen 固件摘要为 9f598350f8efb0188b8db8acec01cc2aec0bc824cc8a10965fc0da7fd885c9f6。
崩溃归档指向 esp_elf_request 入口的 Instruction access fault。固定 SDK 默认
将 XiP PSRAM heap 设为不可执行，已调整原型的 PSRAM 预设保护配置并添加
编译期拒绝错误配置的检查；内部 SRAM PMP 仍启用。此配置修正尚待硬件验证。
修正会允许 PSRAM heap 读写执行，只适合可信应用，不能当作进程沙箱。

20261114-204124-build-18639：修正后的完整编译通过（577584 字节，1 项警告）。
生成的 sdkconfig.h 已确认 PSRAM 预设段保护关闭、XiP 与 ELF PSRAM 加载开启，
内部 SRAM PMP 保护保留。此次仅构建，尚未进行新一轮设备加载验证。

20261114-204947：硬件 A1→B1→A2→B1 全部 PASS，最终 ESP_OK。
同一设备 4553502d4952495301001c2904d08c56，原型 Boot ID
14535764062481530669；恢复后 Boot ID 516054262175234429，原投屏固件
摘要与之前一致。证据目录 .codex-runs/app-container/probe-20261114-204947。
日志中的旧 FAIL 属于保留历史，后续验证脚本只展示和判断最后一次运行。

包存储原型新增 stage/activate 两阶段接口：发布新包时保持旧版活动，
显式切换前重验摘要；可切回旧版，保留用户数据。空间不足拒绝安装，
不自动删除任何其他 App。7 项电脑端存储测试通过，包括模拟提交失败；
这不等于真实 Flash/NAND 掉电原子性已通过。下一步仍是设备存储和常驻桌面。

生命周期推进：新增 ABI 2（publish/start/poll/stop）、可移植 app_runtime 和
app_loader_file 文件加载适配器。停止未完成或失败时保留 ELF，禁止打开另一个
应用或销毁 runtime；启动失败也须排空后再释放。该代码尚未接入开机主循环，
也未替换原型的 ABI 1 硬件证明入口。电脑原生测试使用生产 C 源码和内存检查，
文件加载测试仅替换架构层；不声称已在开发板运行新生命周期。
apps/lifecycle_probe 已单独编译为 ABI 2 ELF（2332 字节），未安装到设备。
完整容器仍缺设备持久存储、包安装协议、首页和投屏服务生命周期迁移。

本轮主机验证：test_runtime.py 编译生产 app_runtime、文件加载适配器和
ABI 2 示例 App，开启 AddressSanitizer/UndefinedBehaviorSanitizer，三组测试通过。
覆盖重复打开、身份/ABI 拒绝、启动中途失败、轮询失败、停止 BUSY/失败时不
卸载代码、文件不存在、重定位失败、未发布或重复发布描述符和宿主表生命周期。
硬件 ELF 重定位本轮由测试替身提供；新组件的 ESP-IDF 全量构建仍需确认。
方屏首页与映屏等待页小样已生成待确认，见 docs/container-ui-baseline.md。

用户已确认方屏布局和底部上滑返回。新增 app_shell 共享原生 UI 控制器、
53 个原生场景对象、中文 Noto 字体及许可证、显式模拟后端。
新增 app_navigation 并通过原生输入分类测试；尚未通过整页的原生渲染和真实
输入交互验证。单指 pointer observer 不能证明物理多触点/取消安全。
旧 Hello World 场景改名 template.json 保留，避免产品命令在两个入口间猜选。
容器自身场景将嵌入固件，未更改 ui_apps 或分区布局。

20261114-210833 构建已下载 esp-gsp 1.5.1，并编译先前的 ABI 2 生命周期代码。
本轮新增 UI 尚待 GSPC 校验和 SDK 重编译，开机入口仍是原型，不可当正式容器安装。
原生预览：bash development/app-container/tools/preview_container_macos.sh。
首次须从官方站点下载 GSPC 0.6.1 / Sim 1.5.1；本执行环境 DNS 受限，需普通终端。

预览工具现已下载。修正 preview_container_macos.sh 的 PATH 后，GSPC 场景
校验、约 66.9 KiB 场景包和 shell_backend 原生 C 编译均已通过。
模拟器在本执行环境启动时报默认端口不可用，尚未到应用初始化/交互验收。
普通终端预览会将完整输出保存到 .codex-runs/app-container/preview-*.log。

20261114-211947：普通终端原生后端初始化及正常清理通过（cleanup=0）；
这只证明启动烟测，尚未覆盖点击或手势。
静态实际渲染发现隐藏按钮未隐藏其图标子元素，现改为容器整组隐藏，
空目录画面已重新渲染检查，残留几何元素消失。场景现为 54 个原生对象。

新增 --check 预览模式，沿官方产品命令启动/关闭原生后端，通过官方 API
注入实际坐标点击/拖动，不直接调用业务回调或修改场景状态。覆盖普通画面
滑动不退出、底部上滑返回、重新打开、桌面按钮、空目录、启动失败和停止失败。
模拟平台只导出只读状态证据；每类保存日志与截图。测试脚本已语法检查，
新的原生后端编译通过；完整自动交互检查仍待普通终端执行，不能标为通过。
命令：bash development/app-container/tools/preview_container_macos.sh --check。

20261114-213145：四组真实指针输入与业务状态检查通过。人工截图复核显示
首页、等待、空目录和停止失败页正常，但启动失败截图未出现错误条，故本轮
视觉验收未通过。原观察点位于平台 read()，早于共享控制器提交完整界面更新。
现把模拟状态证据移到 applied 回调，收到全部 setter 结果后才发布；API 再等
渲染帧后截图，并检查 PPM 中错误条确实出现，避免只凭业务标志报通过。
修改后的原生后端编译通过；正常帧已证实会被错误条像素检查拒绝。
需定向复测：preview_container_macos.sh --check --case start-fail。
此同步修正是否解决缺失提示尚未确认；不得把假设当作已修复的界面结果。

20261114-214522：启动失败定向复测通过，PNG 人工复核确认“无法启动应用”
错误条清晰可见，无文字裁切。visual-review.json 单独记录截图摘要，原始自动
result.json 保持不变。此前主流程、空目录、停止失败截图亦已检查。

设备接线推进：新增 app_desktop，真实初始化 BSP/GSP 与 Iris 屏幕捕获，
专用工作任务独占 app_runtime；界面通过非阻塞队列请求打开/退出，快照使用
短临界区复制。main 已从 ELF 证明入口改为真实桌面启动，UI 自有资源嵌入
固件，不写 ui_apps。旧 test_loader_macos.sh 在连接设备前检查入口并停用，
避免把旧历史证明当作新桌面验收。

当前设备入口传 NULL 应用目录，因此只会显示真实的空桌面；没有模拟安装映屏，
也没有迁移投屏服务。这一版不得作为用户可用投屏容器交付。物理 App 存储、
安装协议与投屏包仍待完成，原投屏板端固件未变更。
20261114-215221 的 SDK 构建被受限环境 psutil 进程表读取权限阻止，尚未走到
新设备适配代码的编译；需普通终端运行 build_container_macos.sh 验证。

20261114-220041：设备端桌面完整 SDK 构建通过，mosaico_shell.bin 为
1401552 字节，无编译/链接错误（构建器计 1 项非编译器警告）。仍未刷入设备。
新增 test_desktop_macos.sh：检查同一设备、空闲队列和未变分区，保存日志/崩溃，
临时更新桌面，核对目标固件/健康启动，保存带身份证据的 480×480 截图，
再恢复最初保存的原投屏包并核对摘要、Boot ID 和保留区。未知更新结果会停止，
不启动竞争写入。截图失败且设备实时身份/空闲状态确认后仍恢复原包。
四项模拟设备流程测试通过：正常恢复、采集失败恢复、未知写入不竞争恢复、
离线不写入。该测试还没有在真实设备运行，不代表完成容器交付。

20261114-220934：空桌面真实上板成功，日志 desktop ready apps=0，480×480
Iris 截图中的中文/布局正常；桌面 Boot ID 2092620000141093701。随后已恢复
iphone_screen，Boot ID 1918515551346388506，摘要仍为
9f598350f8efb0188b8db8acec01cc2aec0bc824cc8a10965fc0da7fd885c9f6。
保留区和分区表校验一致。截图不能证明物理面板颜色或实际多触点手势。

持久存储推进（仅源码）：程序区改为 4 MiB，新增 8.94 MiB app_store，
保留前缀/NVS/ui_apps 不变，分区规划检查已通过。app_storage 只挂载已有
LittleFS；首次仅在全区擦除态确认后初始化，拒绝自动格式化非空损坏区。
五项原生驱动替身测试通过，包括只有最后一个字节非空时仍拒绝格式化。

app_store 读取设备 active.bin / manifest.bin 并验证 CRC、ABI、芯片、身份、
ELF 架构、实际长度和 SHA-256；十项原生测试通过，逐项核对文件与用户数据
未改变。设备 SHA 实现使用 PSA，原生测试使用真实 CommonCrypto SHA。
启动目录会寻找 mirror 包；坏包仅显示错误而不加载、不删除，也不阻止桌面
启动。设备安装/激活协议尚未实现，投屏包还未迁移；没有宣称独立安装完成。

新增 LittleFS 固定依赖 1.23.1。20261114-222546 构建在依赖缓存目录创建时
被当前执行环境权限阻止，尚未完成新存储代码的 SDK 编译。当前真实板卡仍
运行原投屏、旧分区布局；不要用旧临时桌面脚本部署这个新布局（它会主动拒绝）。
下一步普通终端仅运行 build_container_macos.sh 下载依赖并编译，再核对端口
源码及布局迁移方案后安排硬件验证。

运行环境限制：当前受限执行环境无法读取 SDK 组件管理器所需的系统进程表，
也不能写入设备网关的用户目录。完整构建和硬件验证须由普通终端运行；
不修改 SDK 绕过限制，也不绕开官方设备命令访问 USB。


## 2026-11-14 本地接手续进：安装事务底层

已核对固定 SDK SHA 与 LittleFS 1.23.1 源码。新增 app_store 的
read_version/install/activate C API：暂存复制、fsync/close、复制后重验、
不可变目录发布，随后单独以 active.pending → active.bin 切换或显式回退。
已有版本与中断遗留返回 EXISTS；不自动删除残留，不覆盖其他 App 或 data/。
调用方必须独占事务、目录读取与加载；源文件须在调用期间保持稳定。
这些 API 尚未从设备上传协议或桌面运行任务调用，不等于设备安装已接通。

原生生产 C 的 ASan/UBSan 测试共 10 组场景通过：发布不激活、升级/回退、
短写、零写入和部分写入 ENOSPC、同步失败、rename 失败、残留阻止重试、
损坏版本拒绝及路径穿越拒绝；原活动文件/旧版/B 包/用户数据/容器标记保留。
构建脚本已纳入该测试。测试使用 macOS 文件系统与系统调用故障注入，
没有证明真实 Flash 的掉电耐久性。

正式权限审批后完整构建 20261114-225846-build-64787 通过，
固件 1448896 字节；无编译器警告，构建器计 1 项扩展信任提示，另有
5 项固定 SDK Wi-Fi 组件私有 include 的 CMake 提示，未修改上游 SDK。
此前沙盒内构建因 psutil 权限失败。
完整日志：projects/mosaico_shell/.codex-runs/idf-low-noise-build/
20261114-225846-build-64787/raw.log。
本轮没有连接或更新设备。下一步仍须接通受所有权控制的设备上传/安装协议，
处理残留事务的显式恢复，再做正式布局迁移与掉电测试，最后迁移真实映屏 ELF。

## 2026-11-15 上传安装协议源码与本地验证

当前分支 projects/mosaico_shell: feat/app-upload-protocol。新增 app_transfer
生产 C 分块接收、校验、不可变发布、激活/回退、查询和显式释放；
Iris RPC 0x4d41 两方法为非阻塞 submit/status。24 字节状态包含启动 cookie、
顺序号、阶段与结果；同请求重放不执行两次，错 cookie/顺序/并发提交拒绝。
app_desktop 的唯一 manager 在 HOME 执行安装；接收期间阻止启动 App，
成功激活后刷新 mirror 元数据与 UI。未修改手机端和原投屏程序。

电脑端 development/app-container/tools/install_app_macos.py 仅使用 mosaico.py，
显式要求 Device ID、预期 Boot ID 与固件 SHA；保存所有权、发现、实时状态、
日志与崩溃证据；上传异常/超时/重启/其他提交时停止，不自动重试或擦除。
需要新容器已部署，不能对目前原投屏固件直接运行安装。

新增验证通过：生产接收器+生产 store 的 ASan/UBSan 测试（上传/发布/激活/
回退、错序/令牌/长度/CRC/SHA 拒绝、中断后保留），生产 RPC mailbox 隔离测试
（重放/顺序/启动 cookie/前台排斥），7 项电脑客户端测试。已有存储、事务、
生命周期、手势和流程 mock 测试也通过。build_container_macos.sh 已纳入新测试。
目标 RISC-V 编译器用已有 compilation database 编译 desktop/transfer/RPC 三个
真实源文件均通过且无诊断：.codex-runs/app-container/target-compile-20261115-092101。
这只是目标对象检查，不能替代 CMake 配置、完整链接和硬件验证。

完整 SDK 构建 20261115-091936-build-72090 失败在 SDK 依赖管理器读取 macOS
进程列表 psutil.pids() 的权限限制，尚未进入新代码编译/链接。不要改 SDK、
通过终端 GUI 中继绕过限制或把旧 build/mosaico_shell.bin 当新产物。
最新已完整编译的固件仍是上一轮 1448896 字节版本，**不含本轮上传接口**。
本轮没有连接或刷写设备，板上最后确认仍是恢复后的原投屏。

下一步：在正式允许完整构建的本地 Codex CLI 重新运行 build_container_macos.sh，
解决真实编译/链接问题后，补新布局正式迁移与协议实板验证、真实掉电测试。
显式残留文件检查/回收尚未完成；release 只关闭当前上传，不删除、不续传。
成功发布后的源暂存文件会清理；清理失败可返回 IO 但版本可能已发布，须先检查。
每次发布暂时需要约两份 ELF 空间，禁止自动删旧版本或用户数据腾空间。
最后仍须迁移真正映屏 ELF、扩展平台服务 ABI、验证退出排空与画质刷新。
详细协议/所有权见 projects/mosaico_shell/components/app_transfer/README.md。

## 2026-11-15 傍晚：底层版本再次变化，先冻结写入排查

新增 development/app-container/tools/audit_update_state.py，仅从归档的
mosaico.py JSON/JSONL 读取指定设备和 operation。对照本地已评审 Vibe 包及
两工程分区摘要；输出永远是历史观测，不授权设备写入。6 项测试通过，已纳入
容器构建前检查。未修改 SDK、Gateway 版本限制或设备版本记录。
报告：.codex-runs/app-container/update-audit-20261115-reviewed-base.json。

最新已归档设备观测（不是本会话新握手）：
- .codex-runs/mosaico/20261115T083349Z-device-status/raw.log：同一 Device ID，
  Boot 11295609361038534233，recovery / vibe-mode 0.3.0，
  ELF SHA 4cf1cefc5d13439074abfd26ac95cf9ee8924b97a92aeaddbca8824dcf6517c0。
- 分区表 8d28cdded305dd5f31c4a2aec315e4577e8e55f8ade887775d543306e6eb59a6，
  精确匹配官方 reviewed base 的 partition-table.bin 补 0xff 至 4096 字节摘要；
  它不是未知布局：NVS 不变，main_app 0x210000/0xdf0000，无 ui_apps 标签。
  phone 工程表 3c26b245...：main_app 0xcf0000 + ui_apps。
  容器表 036dc088...：main_app 4MiB + app_store + ui_apps。
  所以 phone 和容器均不能在现状用 code-only app-update；只能按正式
  System Update 评估布局迁移和保留边界，不能改表冒充兼容。

重要异常：不要只反复 recover 再 app-update。
20261115T082402Z-recover 的 host.recovery 操作确实写入并验证了 reviewed
0.2.1：Boot 18384656922263048689，ELF
4e4928c8b9a7a606c53ebd3fc146d98dc19b850ad1a9abfa9c8cb6ea09b196ef。
本地 reviewed 及 prepared 的 vibe-mode.bin app_desc 都是这个版本/ELF。
随后 20261115T083301Z-device-status 看到原 iphone_screen 9f598350... 正常，
再进入维护时却重现 0.3.0 的不同 ELF。没有证据说明原因，不能猜自动升级、
篡改版本清单或放松 exact-version 检查来继续。
失败 operation 130bc2a1-8cec-47a7-98cf-7fdc9b0e431c，终态 failed，
错误 Live Recovery version does not match the required product version；
记录停在 recovery_connected 阶段，不应宣称安装成功。

下一步在具有正式设备权限的执行端：先按 mosaico.py 检查所有权、实时身份/
operation/inventory，保存启动日志与 crash，查明为何重现另一个 Vibe ELF；
确认使用的是同一物理设备、活动映射/启动路径及底层镜像来源，再决定兼容迁移。
不要再不加区分地重复 recover，也不要把此处历史观测当成当前设备状态。
本会话执行 mosaico.py iris status --all --json 已被系统拒绝：无法访问
~/Library/Application Support/esp-mosaico/0.2/ownership/locks 下注册表锁。
没有建立实时握手，也没有刷写或擦除。不可通过 UI 终端/命令中继绕过权限。

## 2026-11-15 18:05 后：可执行解决路径——正式 System Update，不再卡在 app-update

更正上一节操作优先级：Vibe 0.3.0 再次出现的原因仍未确定，但不应因此
反复 recover 或一律阻止所有更新。之前失败的是 iris install/app-update，
其 reviewed precondition 要求精确 0.2.1；官方 System Update 独立地按包的
minimum_recovery_version 校验，同时正式更新分区表，保留底层固件与 bootloader。
已直接用官方 factory_recovery_version.h 编译运行断言确认：0.3.0 与 0.2.1
都满足包最低版本 0.2.0，0.1.9 不满足。未改任何保护检查，设备仍有最终校验权。

发现此前两个 build/*-system-update.irisfw 都已过期：
phone 包 application 1611792 字节，不是已编译的诊断版 1613376 字节；
shell 包仍含旧 main_app 布局及 1401552 字节程序，不是新布局和 1452992 字节程序。
因此不能直接用 --skip-build 或现有 build 包迁移。
已用官方 prepare_system_update.py 与 system_update_bundle.py 离线重新打包，
逐项校验组件大小/SHA、BIN、ELF app_desc SHA 与当前分区表；没有设备写入。
固定包及清单：.codex-runs/app-container/ready-bundles-20261115-180537/verified.json。
phone bundle 375e92a72caca2c200283690a7ca3645a8f959cbf7828a0b9cf748d7b7ad1a23；
shell bundle 8b521346189ab422025867fe4c44ffdc75598590b20ba1650ed0257d41162daf。
两包仅 partition_table + application，不含 bootloader/Vibe/NVS/app_store 数据镜像。
旧包、稳定恢复备份全部保留。

新增工具：development/app-container/tools/migrate_container_macos.py；入口
bash development/app-container/tools/run_container_migration_macos.command。
此脚本绑定上述 verified.json，不自动选择其他包。步骤：
1. 离线确认包与当前 BIN/分区表匹配。
2. 仅通过 mosaico.py 检查所有权、设备、空闲队列、已识别布局，归档日志与崩溃。
3. 正式 System Update 到诊断投屏版；从 iphone_screen 控制项目 cwd 提交 --bundle，
   不附带不兼容的 --project 参数；验证新 Boot、精确 ELF、分区表、bootloader 保留。
4. RPC 0x4d42 扫描新 app_store 区域。要求全部读取、全 0xff 且独立区域 SHA 匹配；
   非空、超时、设备中途重启/变化均停止，不格式化、不继续迁移。
5. 再正式 System Update 到空容器，验证并保存属于当前 Boot 的 480×480 截图。
任何未知更新结果不重发、不自动恢复、不发起 ROM 操作。不会宣称独立映屏或断电
验收已完成。脚本当前没有安装测试 App，容器就绪后接续设备端安装和真实映屏迁移。
8 项原生 Python 工作流模拟测试通过（无硬件）：成功路径、非空拒绝、错误身份、
第一次/第二次更新未知结果、扫描中重启、独立空白摘要验证。
测试已纳入 build_container_macos.sh；两包再次用 load_bundles 验证通过。

本会话实时设备注册表权限仍不可用，故脚本尚未实板执行；未再次触碰设备。
在已授权本地 Codex CLI/用户终端运行上述入口，检查 migration-*/result.json
后接着开发。不要再运行此前 install/recover 循环。

## 2026-11-15 晚：空容器实板已成功，正在迁入真正独立映屏

已读实板证据 .codex-runs/app-container/migration-20261115-181807-406677/result.json：
container_ready=true、blank_region_verified=true；Boot 4592503604951880113，
容器 ELF 3d5a487c58547d8afaeff4a44253faac41a8d2c154defc4f5ca2451c74165fbb。
当时 mirror_migrated=false，因此用户看到空桌面是尚未完成 App 安装，不能当最终交付。

当前源码分支 feat/independent-mirror-app，容器源码版本 1.1.0（未完整链接/部署）：
- SDK mosaico_host_v2 可选 platform 尾扩展；旧 app descriptor ABI 不变。
- apps/mirror/main.c 是独立业务 ELF：选择 SSID/密码/HTTP 路径及格式、校验帧、
  管理缩放与统计、调用消费控制键、start/poll/stop。不是宿主 app_receiver 的空入口。
- app_platform 为通用 AP/HTTP latest-upload 队列、JPEG/RGB565 canvas、板键/HID 服务。
  HTTP/渲染/按键回调只引用宿主内存，不进入 ELF。close 加入 HTTP、关闭 AP、
  通过 GSP canvas stop/flush/release 排空后才释放内存；BUSY 保留代码与资源。
- 显示始终由一个 GSP presenter 拥有；原生 canvas 显示 RGB565 视频，保留上滑退出。
  JPEG big endian 转 native little endian，240 反向就地扩至 480；官方 TE compose=2。
- 只读复用原 app_shutter BLE 服务至宿主，全局至重启以保留配对；不修改手机工程。
  BT NimBLE 配置写入源码 defaults，build helper 仅调整同名 generated 配置，无 fullclean。

已经通过的本地验证：
1. mirror ELF 单独链接 --no-undefined，无 SDK/libc 未解析导入，当前 3472 字节，
   out/mirror/1/manifest.json 中 SHA 前缀 1e72b0e3c38c，ABI 2，app_id=mirror。
2. 生产 App 的 ASan/UBSan 服务替身测试：协议/帧归还/缩放/HID/失败启动/延迟停止/重开。
3. 生产像素转换全图颜色与 240->480 每像素验证；生产 image adapter 的 JPEG/GSP
   替身测试：双缓冲借用、flush 延迟、提交/分配失败、重开。
4. 原 runtime/file loader/lifecycle 测试通过；7 项部署决策模拟测试通过。
5. 6 个宿主修改源文件目标 RISC-V 对象编译无诊断（不等于完整链接）：
   .codex-runs/app-container/mirror-target-20261115-194026/result.json。
   随后 app_display 的双 compose/perf_log 目标对象单独编译通过。
6. 原生 GSP 五种输入/渲染检查 normal/empty/start-fail/stop-fail/video 通过：
   .codex-runs/app-container/ui-check-20261115-194154。video 是明确的绿色帧 fixture，
   验证真实 canvas 显示及两次上滑返回，不是实际手机视频。已查看 video/returned.png，
   映屏图标与桌面正确。sim Unix socket 受限，使用官方支持的本机 TCP API 后通过。

下一步入口（不要再运行初始空白迁移）：
bash development/app-container/tools/install_mirror_app_macos.command
这个脚本自动完整 SDK build + 新 native tests + 五场景 UI checks，然后
调用 deploy_mirror_app_macos.py：仅对当前空容器或本轮新固件执行；通过 mosaico.py
正式 System Update 更新宿主通用 ABI（分区固定为已部署的 036dc088...，不格式化
app_store），再通过已有 RPC 上传/校验/发布/激活真实 mirror ELF并保存同 Boot 截图。
已存在活动 mirror 则停止重复安装；未知写入/上传不重试，不 recover。

本会话没有实板访问权限，故本轮尚未完整 SDK build、刷入新宿主或安装 mirror。
设备最后确认仍为空容器 1.0.0 / 3d5a487c...。不要把 target objects 或旧 build BIN
当成新镜像。完整 build/链接需本地终端执行入口，失败按其日志修复，不扩大写入范围。
安装后需用户实板点映屏、连接 Mosaico-Screen / 88888888、发起屏幕广播，实测画质、
颜色、上滑退出与 BLE。实际 LCD 30fps 未验证；提交统计使用 submitted/submit_fps_x100，
不冒充 displayed/LCD 帧率，手机诊断实际 FPS 暂可能为空。真实断电保留仍未验证。

## 2026-11-15 20:13 启动诊断：未重启，但 UI 确认启动失败；根因尚未证明

用户执行 launch-diagnosis-20261115-201256-957336。before/after 同 Boot
5922985760672994270、同宿主 ELF 49cc4b44...；截图显示「无法启动应用」。
因此不是图标未安装，也不是本次崩溃后重启。free_internal=49187，min=25508；
memory RPC 两次均失败，不应伪造完整内存快照。crash archive 指向旧 main/elf_request
记录且无本次失败 Boot 证据，不能用来声称这次 App 崩溃。日志混有历史 console，
没有明确的新加载/启动失败码，不能仅凭 49KB 剩余就宣布 Wi-Fi OOM。

新增诊断增强源码（本轮未实板部署，不能宣布启动问题已修复）：
- file loader 分阶段 -10..-18 错误码，原生 errno/relocate/publication 日志。
- 通用网络 API 记录/输出 netif/Wi-Fi/HTTP 具体 SDK 错误，不改内存配置碰运气。
- desktop 增加 0x4d41 method3 排队 open/home 和 method4 只读 36B DPS1 快照。
  manager 实际处理 OPEN 才增加 attempts，状态报告原生 runtime_result/platform_error。
- deploy_mirror_app_macos.py 支持 --keep-existing --verify-start；在已确认的49cc4b44...
  宿主上更新诊断代码，保留已安装 mirror/version1、不重新发布不可变版本；自动请求一次
  启动并等待新 attempt 与2秒稳定 WAITING/OK，失败自动归档日志/crash/截图，不重发写入。
- 入口 bash development/app-container/tools/check_mirror_start_macos.command。
  这是诊断增强与启动验证流程，不承诺未知根因已修复。无需用户再手动点图标采集。
- 9 项部署/保留/自动启动成功失败测试通过；runtime/fileloader ASan/UBSan测试通过。
  四个目标对象编译无诊断：startup-diagnostics-target-20261115-203213/result.json。
  完整 SDK 链接与实板更新仍需本地有权限的终端运行入口。

下一步读取新 mirror-install-* 的 startup-status/app_loader/platform/desktop 记录，
依据真实错误码做对应修复；不要对存储格式化，也不要重复安装 mirror/version1。
