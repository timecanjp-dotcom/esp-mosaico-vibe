# 独立映屏 App

main.c 单独编译为 RISC-V PIC ELF，入口仅发布 ABI 2 描述符；真实的启动、
协议与帧处理在这个 ELF 的 start/poll/stop 中执行，不是宿主投屏服务的空壳。
App 选择 Mosaico-Screen / 88888888、8080、/info、/frame、JPEG MIME、
240 传输尺寸与缩放状态，检查帧、维护统计、处理单击缩放/双击消费控制键。
手机工程与原 ReplayKit 相机处理不变。硬件解码/显示/网络由通用平台驱动提供。

需要新的容器 1.1.0 平台表扩展，入口先校验 host.size/platform.abi，旧容器
会拒绝加载而不是解引用不存在的函数。已有 ABI 2 应用描述符不变，旧应用可
继续使用新宿主；新 ELF 没有 unresolved SDK/libc 导入。

build_probes.py 生成 out/mirror/1/manifest.json 和 app.elf。
install_mirror_app_macos.command 先运行完整构建及原生检查，再更新容器接口，
最后通过 mosaico.py RPC 上传/校验/发布/激活 mirror，保存同 Boot 的桌面截图。
此过程保持已有 app_store 布局，不再跑初始空白迁移，也不重格式化现有存储。
未知结果停止，不自动重新刷写；已存在活动 mirror 则拒绝重复覆盖。

安装成功后需要实板点击「映屏」，连接 Wi-Fi 并由用户发起 iOS 屏幕广播。
30 fps 是目标，尚未实测；submitted 指提交给 GSP 的帧数，不冒充 LCD 实际帧数。
初版手机诊断页可能不显示实际刷新率，因为暂未提供伪造的 displayed 计数。
