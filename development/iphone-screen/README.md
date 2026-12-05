# Mosaico Screen

See [implementation guide and validation status](../../docs/iphone-screen.md).

## iPhone 加入开发板 Wi-Fi

- **投屏**：在板端打开「映屏」，在 App 的投屏页点「连接开发板 Wi-Fi」。
  iOS 确认加入 `Mosaico-Screen` 后，App 检测投屏服务，设备就绪才启用屏幕分享。
- **录音**：在板端打开「传到手机」，在 App 输入六位连接码。
  需要连接时，iOS 会询问是否加入 `Mosaico-Screen`，加入后继续导入。
- **照片**：点「连接照片热点」，输入板端屏幕显示的 `Mosaico-Photo-xxxx` 名称和密码。
  确认加入后即可读取开发板相册。二维码分享继续使用原有入口。

主 App 使用 Hotspot Configuration 签名能力。广播扩展沿用自身的签名配置。
投屏热点采用持久配置，以便切到其他 App 后仍可继续广播。相机热点采用临时配置。
保存签名后，在 iPhone 上分别验证系统加入弹窗、取消后手动重试、投屏切换 App 和照片下载。
