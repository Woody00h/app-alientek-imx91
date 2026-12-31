# i.MX91 音乐播放器

在正点原子 ATK-DLIMX91S 上通过 Qt Widgets 播放本地音乐。界面适配 1024×600 LCD 和 GT911 触摸屏，支持播放列表、暂停和继续、上一首和下一首、进度拖动、软件音量。播完一首会自动播放列表中的下一首。

支持 MP3、PCM WAV、FLAC、Vorbis、Opus、AAC 和 ALAC。FFmpeg 将音频解码为双声道 48 kHz S16_LE PCM，经 ALSA 送到板载 ES8390。频谱使用已写入声卡的 PCM，分别计算左右声道的 4096 点 Hann FFT，再按频带合并声道功率。图表约每秒更新 30 次，频率轴使用对数刻度，纵轴为 dBFS。FFprobe 提供曲目时长。音量和上次打开的目录会保存到 Qt 用户设置。

## ARM64 构建与安装

本工程沿用 `qt-imx91` 的 Qt 6.8.5 SDK 和 LinuxFB 启动脚本。主机需要 AArch64 GCC/G++、CMake、Ninja、make 和已解压的 FFmpeg 源码。Qt SDK 的构建方法见 [Qt 运行环境说明](../qt-imx91/README.md)。在 `~/imx91/app/music-player` 下执行：

```sh
./build-arm64.sh /path/to/ffmpeg-8.0.4
```

可用 `IMX91_APP_DIR` 指定现有应用工程，用 `QT_IMX91_BUILD` 指定 Qt SDK 的构建目录。也可设置 `CROSS_COMPILE`、`IMX91_TARGET_ROOT`、`BUILD_DIR` 和 `JOBS`。构建产物为 `build/imx91-music-arm64.tar.gz`，包含播放器、FFmpeg 和 FFprobe。

在 NFS 开发主机上，把安装包解压到板端根文件系统的 `/opt`：

```sh
tar -xzf build/imx91-music-arm64.tar.gz -C ../../rootfs/opt
```

LCD 和触摸屏使用 [LCD 专用设备树](../../linux-7.3.9/README.md#7-启用-alpha-的-lcd-和触控)。板端需有已安装的 `/opt/imx91-qt`、`libasound.so.2` 和可用的声卡。连接耳机，通过开发板串口运行：

```sh
aplay -l
/opt/imx91-music/run-music
```

选择「添加音乐」打开本地或 U 盘里的文件，也可在启动时传入一个或多个文件路径。播放器自动选择板载 ES8390，其他声卡可用 `--device` 指定。如果板端硬件音量过低，可按 [板载音频说明](../../linux-7.3.9/README.md#6-验证板载音频) 调整左右 DACL 和 DACR。

```sh
/opt/imx91-music/run-music --device hw:ATKES8390,0 /mnt/usb/song.flac
```

检测时可用 `IMX91_FB`、`IMX91_TTY`、`IMX91_TOUCH` 和 `IMX91_TOUCH_OPTIONS` 覆盖板端显示和触摸配置。可通过 `--decoder`、`--probe` 指定其他 FFmpeg 和 FFprobe 可执行文件。

如果文字显示为方框，请确认通过 `run-music` 启动并检查 `/opt/imx91-qt/fonts/NotoSansCJK-Regular.ttc` 可读。播放器通过 `run-qt` 设置的 `QT_QPA_FONTDIR` 显式加载该字体，适配未启用 fontconfig 的板端 Qt。Qt 安装在其他目录时，可用 `IMX91_QT_DIR` 指定。

## 主机预览

Linux 主机安装 Qt 6 Widgets 开发包、FFmpeg 和 libasound 后，在 `~/imx91/app/music-player` 下执行：

```sh
cmake -S . -B build/host -G Ninja
cmake --build build/host
build/host/imx91-music /path/to/song.flac
```
