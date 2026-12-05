# iPhone 投屏性能调查（2026-11-14）

## 已知实测与限制

2026-11-14 手机前台静止 App 页面：显示计数差分约 0.5 fps，最近单帧
解码、放大与 LCD 合计约 237.8 ms。静止页面不能用于持续运动帧率验收。
合计时间也不能直接归因于 JPEG；下一版本拆分 JPEG、放大、LCD 三项。

## 第一方参考

- 乐鑫 S31 JPEG 文档：800×480 YUV422 → RGB565/RGB888 的单独解码测试
  为 138 fps；CPU 360 MHz、PSRAM 200 MHz，仅运行 JPEG 代码。该数据并非
  当前板卡 320 MHz、Wi-Fi 投屏或 CO5300 全链路成绩。
  https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-reference/peripherals/jpeg.html
- 乐鑫 S31 SPI 文档：小事务受事务间隔影响，队列/中断涉及调度开销；
  允许队列化事务，PSRAM DMA 有对齐与带宽要求。
  https://docs.espressif.com/projects/esp-idf/en/latest/esp32s31/api-reference/peripherals/spi_master.html
- 乐鑫 LCD 总览：S31 QSPI 360×360 和 320×480 的 LVGL 基准为 60 fps。
  分辨率、界面、面板均不同，不能视为本项目 480×480 Wi-Fi 视频保证。
  https://docs.espressif.com/projects/esp-techpedia/en/latest/esp-friends/advanced-development/lcd-application-note/overview.html
- 同板、同版本 BSP USB 扩展屏：整帧提交 esp_lcd_panel_draw_bitmap，
  原尺寸 JPEG 缓冲复制后提交，非原尺寸采用 PPA 缩放。USB 与 Wi-Fi 链路不同，
  这里只复用同 CO5300 的提交模式，不引用其未知全链路帧率。
  https://github.com/esp-mosaico/esp-mosaico-bsp/blob/5f88b91e1be055d1d3674364123b2779a1758377/examples/usb_extend_screen/main/app_lcd.c
- Twilio 官方 ReplayKit 示例具有帧率历史、重传、重复帧处理，并按内容类型
  选择发送策略。说明采集/发送/显示帧率需分开验证，不等于所有时刻固定帧率。
  https://github.com/twilio/video-quickstart-ios/blob/master/ReplayKitExample/ReplayKitExample/ReplayKitVideoSource.swift
- Apple ReplayKit 回调说明：当前 processSampleBuffer 调用返回前不再次调用。
  本项目继续把编码放到独立队列并限制样本持有数量，避免阻塞采集回调。
  https://developer.apple.com/documentation/replaykit/rpbroadcastsamplehandler/processsamplebuffer(_:with:)

## 对照代码后的调整

原实现每帧执行 60 次 8 行绘制，每次重设面板窗口并等待 DMA；这是可定位的
额外同步开销，但还不是 237.8 ms 原因已经被证明。固定 IDF 的 SPI LCD
驱动本来就支持把一整帧拆成总线允许的块，保持 CS 并在最后块才发完成回调。
因此改为单次整帧绘制，由该驱动排队；保留 BSP 的 40 MHz 与 PSRAM
非直接 DMA 设置，避免同时改变多个硬件因素。240→480 采用原地反向放大，
避免新增全帧缓冲，并以地址消毒测试校验每个输出像素和缓冲边界。

RGB565 480×480 每帧 460800 字节，在四线 40 MHz SDR 的理想数据阶段
需 23.04 ms（本项目计算，非实测），30 fps 总预算 33.33 ms，只剩约
10.29 ms 用于其余串行阶段。该计算忽略命令、拷贝与调度，不能据此保证 30 fps。

## 验收

在 App 开启连续移动测试图案，同时广播至少 15 秒；记录实际显示计数差分
fps、JPEG/放大/LCD 分段耗时，排除启动的前几个窗口。不用静止页面判定
最大吞吐。不把接收确认次数当成显示次数，不把目标 fps 当作测量值。
若 LCD 单独超过 33.33 ms，则优先优化显示，继续降 JPEG 质量不能解决它。
若 LCD 足够快但持续运动 fps 低，再测采集、编码和网络，避免无依据换协议。

## 相机双端黑屏：测试环境冲突

用户确认手机和开发板相机预览均黑屏。Apple Device Hub 文档明确说明，
远程交互实体设备时不能访问相机/麦克风，Camera 等低优先级应用可能产生
空白视频。这与当时正在使用的 Device Hub 状态一致，构成明确排查方向。
2026-11-14 已退出 Device Hub，不能在验证相机时再次连接。
仍需用户在实体手机重开 Camera，验证手机预览和投屏是否恢复；尚未宣称解决。
https://developer.apple.com/documentation/xcode/interacting-with-your-app-in-device-hub
