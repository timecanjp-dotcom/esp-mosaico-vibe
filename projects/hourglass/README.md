# 像素沙漏

Mosaico 480×480 容器独立 App。左侧是竖长的像素沙漏，右侧显示剩余时间、状态和当前可用的操作。自由模式下，大颗粒沿屏幕平面内的重力方向连续下落，颗粒可沿斜壁滑动并落入下仓。平放时沙粒基本静止，翻转后可以再次流过瓶颈。

点「设置倒计时」分别调节分钟和秒钟，时长为 1 秒至 59 分 59 秒。确认后将开发板竖直放好，静置约 0.75 秒就开始。瓶颈下方的小沙粒加速下落到下仓当前堆积面，沙量按已用时间从上仓移至下仓，结束时显示 00:00，可再次设时。倒计时中用力来回摇晃会清除计时并回到自由流沙。轻抬或单次碰撞会保留计时。

## 构建与预览

从工作区根目录执行。

```sh
.tools/host-python/bin/python projects/hourglass/tools/build_app.py --version 7 --output projects/hourglass/dist/7
bash projects/light_camera/tools/env_macos.sh python mosaico.py project sim --project projects/hourglass --interactive
```

模拟器在确认设时后先模拟平放，再切到竖直。设置环境变量 `MOSAICO_HOURGLASS_SIM=shake` 可模拟运行中摇晃，设为 `flip` 可预览自由流沙翻转。

安装包由 `dist/7/app.elf` 和 `dist/7/manifest.json` 组成。它使用支持独立场景、动态坐标和 `acceleration` 的现有容器。使用工作区的 `development/app-container/tools/manage_apps_macos.command install` 安装。
