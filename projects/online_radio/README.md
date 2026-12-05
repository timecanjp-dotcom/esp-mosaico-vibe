# 在线收音机（独立容器 App）

当前通过机身扬声器播放国内 FM 电台的 北京广播 HTTPS HLS/AAC 直播流，沿用当前容器的深色背景、圆角卡片、橙色主按钮和统一返回。默认北京文艺广播 FM87.6，另有北京音乐 FM97.4、北京交通 FM103.9；上一台/下一台循环切换，播放中先排空旧任务再连接新台。播放/停止共用主按钮，音量每次调整 10，范围 0–100，进入时为 60。退出先排空音频/网络任务再卸载 ELF；重播重新连接实时电台，不保留旧音频位置。

需要带 `mosaico_audio_v1` 可选服务尾部、并声明 `MOSAICO_AUDIO_FORMAT_HLS_AAC_TS` 能力的新容器。旧容器会在入口检查时拒绝启动。这项能力升级需要更新一次容器，之后界面和电台逻辑独立安装。保留相机、投屏、手机蓝牙快门、照片和 Wi-Fi 配置。首版不提供蓝牙耳机、电台搜索、收藏或后台收听。

## 手机管理电台

在开发板桌面右下角点「热点」。如果热点已关闭，点「开启热点」。手机加入屏幕显示的 `Mosaico-Screen` 热点，再打开 Mosaico 的「收音机」。可以添加、修改和删除电台，总数上限是 16 个。电台名称可使用最多 60 字节的 UTF-8，板端字库无法显示的字会用问号代替，手机仍显示完整名称。

电台地址支持 HTTPS MP3 直链或当前播放器兼容的 HLS/AAC `.m3u8` 媒体列表。打开收音机时会加载保存的列表。已保存列表在重启后保留。全删后列表保持为空，首次使用时才载入三个预置电台。

手机管理使用开发板热点上的本地服务，需要支持该服务的容器固件和新版手机 App。

构建（固定 SDK / GSP 工具；产物默认存到已挂载的外置盘）：

```sh
bash projects/light_camera/tools/env_macos.sh python projects/online_radio/tools/build_app.py --version 7 --output $WORKSPACE/Codex/ESP-Mosaico-validation/radio-tcp-window-20261118/app
```

发布后使用递增版本，不覆盖旧包。交付为 `manifest.json` + `app.elf` 文件夹。顶层 CMake 拒绝独占固件构建；不要向设备刷入独立模板固件。

控制器测试使用 `tests/test_radio.c`，生成 UI IDs 后与 `app_radio.c` 一起由本机 C 编译器编译执行。原生 GSP 后端位于 `components/app_radio/host`，使用仓库的 sim_bridge 工具构建；`tools/check_native.py --build-dir <原生构建目录> --output <证据目录>` 验证实际指针操作。音频在模拟器内是合成状态，不发声、不连接网络。

[组件职责与生命周期](components/app_radio/README.md)；[项目状态](../../docs/online-radio.md)。
