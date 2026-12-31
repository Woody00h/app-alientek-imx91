# ATK-DLIMX91S 网络收音机

本应用移植了 Alpha 网络收音机的界面和 12 个电台，支持换台、播放和停止、音量保存及有限次数的自动重连。

## 交叉编译

先按 [Qt 运行环境说明](../qt-imx91/README.md) 准备 Qt SDK 和 ARM64 工具链。然后在 `~/imx91/app/radio` 下执行：

```sh
mkdir -p build/sources
(
    set -e
    cd build/sources
    curl -fLO https://ffmpeg.org/releases/ffmpeg-8.0.4.tar.xz
    tar -xf ffmpeg-8.0.4.tar.xz
)
./build-arm64.sh build/sources/ffmpeg-8.0.4
```

也可将已有的 FFmpeg 源码目录作为参数。本机已有源码位于 `/home/woody/alpha/woody/app/radio/build/sources/ffmpeg-8.0.4`。默认使用 `../qt-imx91/build` 的 Qt SDK，可通过 `QT_IMX91_BUILD` 指定其他位置。脚本还支持 `CROSS_COMPILE`、`IMX91_TARGET_ROOT`、`BUILD_DIR` 和 `JOBS`。

安装包为 `build/imx91-radio-arm64.tar.gz`，包含 FFmpeg。

## 部署与板端操作

按 [Qt 运行环境说明](../qt-imx91/README.md) 安装板端 Qt 并验证 LCD 与触控。确保板载 ES8390 驱动可用。现有 BusyBox 根文件系统已安装 `aplay`、`amixer` 和 `libasound`。在 NFS 主机的 `~/imx91/app/radio` 下部署：

```sh
tar -xzf build/imx91-radio-arm64.tar.gz -C ../../rootfs/opt
```

使用其他根文件系统时，可在板上把安装包解到 `/opt`。退出触控测试，插入耳机，在开发板串口运行：

```sh
aplay -l
/opt/imx91-radio/run-radio
```

点击电台名称或使用 Previous / Next 换台，Play / Stop 控制播放。Volume 滑块调整 ES8390 左右声道的 DACL 和 DACR，初始音量 40%。音量会写入用户的 Qt 设置目录，如 `/root/.config/ALIENTEK/Imx91Radio.conf`。设置目录需可写。Exit 或 Esc 关闭应用。

程序自动从 ALSA 注册信息定位 ES8390 的 PCM 设备，也可手动选择：

```sh
/opt/imx91-radio/run-radio --device hw:ATKES8390,0
```

FFmpeg 将直播转为双声道、48 kHz、S16_LE PCM，通过管道交给 `aplay`。板载耳机输出以 `aplay -l` 显示的设备为准。

`/opt/imx91-radio/stations.json` 可编辑，每项需提供 `name` 和直播 `url`，`genre` 可选。内置 FFmpeg 支持 HTTP MP3、ADTS AAC 及使用 MPEG-TS 或 ADTS AAC 分片的 HTTP HLS。HTTPS 电台需要通过 `--decoder` 指定支持 TLS 的 FFmpeg。使用有线 NFS 直连时，公网电台需要另一条含默认路由和 DNS 的联网路径，例如板上的 USB Wi-Fi。用 `ip route` 和 `cat /etc/resolv.conf` 检查网络。直播源内容和地址由电台提供方维护。
