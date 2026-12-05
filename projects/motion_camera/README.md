# 感应相机

Mosaico 容器独立 App。需要支持 `mosaico_motion_camera_v1` 的容器固件。
板载相机由容器管理，官方交互模块的 AS312 提供触发信号，照片保存到光影相机相册。
iPhone 和安卓继续通过已有的「相机」页面查看和下载照片。

进入 App 后点「启动感应」。倒计时 5 秒后熄屏，后续每次新的 PIR 有效电平可拍一张照片，
最短间隔 3 秒。双击屏幕或从底部上滑可停止并返回桌面。倒计时可以取消。
重启需要手动进入并启动。亮度只在感应期间临时置零，退出后恢复系统设置。

从工作区根目录构建安装包和启动本机预览。

```sh
.tools/host-python/bin/python projects/motion_camera/tools/build_app.py --output projects/motion_camera/dist/1
bash projects/light_camera/tools/env_macos.sh python mosaico.py project sim --project projects/motion_camera --interactive
```

`dist/1` 中的 `app.elf` 和 `manifest.json` 一起安装。为后续发布指定新的目录与 `--version`。
预览使用与开发板共用的 GSP 场景和 C 控制器，硬件由桌面适配器模拟。
可用 `MOSAICO_MOTION_SIM_CASE=missing` 或 `full` 查看启动受限状态。
