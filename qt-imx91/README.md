# ATK-DLIMX91S Qt 运行环境和触控测试

Qt 6.8.5 为 i.MX91 的 BusyBox/glibc 根文件系统提供 Core、Gui 和 Widgets。LinuxFB 使用 LCDIF 的 `/dev/fb0`，evdev 读取 GT911 电容触控。触控测试适配 Alpha ATK-MD0700R（1024×600）和 i.MX91 LCD 转接板。

## 交叉编译

以下命令使用 Ubuntu 26.04 的 ARM64 工具链和与之匹配的板端运行库。在 `~/imx91/app/qt-imx91` 下执行：

```sh
sudo apt install build-essential g++-aarch64-linux-gnu cmake ninja-build fonts-noto-cjk curl
mkdir -p build/sources
(
    set -e
    cd build/sources
    archive=qtbase-everywhere-opensource-src-6.8.5.tar.xz
    curl -fLO "https://download.qt.io/archive/qt/6.8/6.8.5/submodules/$archive"
    printf '%s  %s\n' fc95010e94d8b1ec342eda9281fd278d5f096cf9ad8f1a0adfba9575438b0abc "$archive" | sha256sum -c -
    tar -xf "$archive"
)
./build.sh build/sources/qtbase-everywhere-src-6.8.5
```

已有同版本的 Qt 主机工具时，可用 `QT_IMX91_HOST` 指定其目录。本机已有主机工具位于 `/home/woody/alpha/woody/app/qt-alpha/build/host`。可通过 `JOBS` 调整并行数，也可设置 `CROSS_COMPILE`、`IMX91_TARGET_ROOT` 和 `BUILD_DIR`。更换 Qt 版本或工具链时使用新的构建目录。

| 产物 | 默认位置 |
| --- | --- |
| Qt 板端运行包（含 CJK 字体和触控测试） | `build/imx91-qt-arm64.tar.gz` |
| Qt 交叉开发 SDK | `build/sdk/` |
| Qt 主机工具路径 | `build/qt-host-path` |

交叉编译 Qt Widgets 应用时，在 CMake 中使用本目录的 `aarch64.cmake`，将 `Qt6_DIR` 指向 SDK 内的 `lib/cmake/Qt6`，将 `QT_HOST_PATH` 设为 `build/qt-host-path` 文件里的目录。若为 Qt 设置了不同的 `BUILD_DIR`，用 `QT_IMX91_BUILD` 将收音机或播放器指向该目录。

## NFS 部署和触控测试

在 NFS 主机的 `~/imx91/app/qt-imx91` 下将运行包解到板端根文件系统：

```sh
tar -xzf build/imx91-qt-arm64.tar.gz -C ../../rootfs/opt
```

使用其他根文件系统时，可在板上把运行包解到 `/opt`。按 [BSP 的 LCD 说明](../../linux-7.3.9/README.md#7-启用-alpha-的-lcd-和触控) 使用同一次构建的 ARM64 Image 与 `imx91-atk-dlimx91s-lcd.dtb` 启动。内核需启用 DRM fbdev 仿真、evdev 和 Goodix。

通过板端串口运行：

```sh
ls -l /dev/fb0 /dev/input/event*
grep -A6 Goodix /proc/bus/input/devices
/opt/imx91-qt/run-qt
```

在屏幕四角分别点按和滑动，确认坐标和颜色。可通过 `IMX91_FB` 和 `IMX91_TTY` 指定 framebuffer 和虚拟终端。如有多个触控设备，可用 `IMX91_TOUCH=/dev/input/eventN` 指定设备。若需旋转触摸坐标，可设置 `IMX91_TOUCH_OPTIONS=rotate=180`。
