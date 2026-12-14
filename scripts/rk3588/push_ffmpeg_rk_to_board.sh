#!/bin/sh
# 把 build_ffmpeg_rk.sh 编好的 FFmpeg（ffmpeg-rockchip 7.0）+ OpenSSL 3 + x264 推到板子：
#   库       → /userdata/ffmpeg-rk/lib   （RambosPlayer 和这些库自己的 rpath 都指向这里）
#   命令行   → /userdata/ffmpeg-rk/bin   （ffmpeg / ffprobe，用来在板子上单独验证硬编解码）
# 和本地一样就跳过（比较一份清单的 md5），run / deploy 脚本每次都可以放心调用。
#
# 用法：scripts/rk3588/push_ffmpeg_rk_to_board.sh
# 可选环境变量：
#   ADB=/path/to/adb    adb 不在 PATH 里时指定
#   ADB_SERIAL=xxxx     同时连了多台 adb 设备时，指定板子的序列号（adb devices 第一列）
#   RK_WORK_ROOT        和 build_ffmpeg_rk.sh 一致（默认 ~/rk-toolchain）

: "${RK_WORK_ROOT:=$HOME/rk-toolchain}"
INSTALL_DIR=$RK_WORK_ROOT/ffmpeg-rk7
BOARD_DIR=/userdata/ffmpeg-rk          # /userdata 重启不会清空（/tmp 会）

if [ -z "$ADB" ]; then
    if command -v adb >/dev/null 2>&1; then
        ADB=adb
    elif [ -x "$HOME/Documents/Android_Env/sdk/platform-tools/adb" ]; then
        ADB="$HOME/Documents/Android_Env/sdk/platform-tools/adb"
    else
        echo "找不到 adb（Ubuntu: sudo apt install adb；或设置 ADB=adb的路径）" >&2
        exit 1
    fi
fi
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB -s $ADB_SERIAL"
fi

if [ ! -x "$INSTALL_DIR/bin/ffmpeg" ]; then
    echo "本地没有编好的 FFmpeg（$INSTALL_DIR），先运行 scripts/rk3588/build_ffmpeg_rk.sh" >&2
    exit 1
fi

$ADB start-server >/dev/null 2>&1
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 没找到板子。检查：板子开机了吗？OTG 线（TypeC0 口）插好了吗？执行 adb devices 看看" >&2
    exit 1
fi
# 确认连的是 RK 板子，不是手机（只连着手机时 get-state 也会成功）：板子上有 MPP 的设备节点 /dev/mpp_service。
# adbd 不回传退出码，所以看输出文字
IS_RK_BOARD=$($ADB shell "test -e /dev/mpp_service && echo yes" < /dev/null | tr -d '\r')
if [ "$IS_RK_BOARD" != "yes" ]; then
    echo "adb 连着的设备上没有 /dev/mpp_service，不是 RK3588 板子。执行 adb devices 看看，用 ADB_SERIAL=板子序列号 指定" >&2
    exit 1
fi

# 程序运行时按 soname 找库（readelf -d 里 NEEDED 那几行），soname 都是 libxxx.so.<主版本号> 这种形式，
# 所以只推名字正好是这种形式的文件（libavcodec.so.61、libssl.so.3、libx264.so.165 ...）。
# 本地它们多半是软链接（libavcodec.so.61 → libavcodec.so.61.3.100），adb push 推的是指向的文件内容，
# 板子上得到普通文件，名字就是 soname，正好
SONAME_FILES=$(cd "$INSTALL_DIR/lib" && ls | grep -E '^lib.+\.so\.[0-9]+$')

# 清单：每个要推的文件的 md5（-L 跟随软链接），板子上存一份，下次一样就跳过
md5_of() { if command -v md5 >/dev/null 2>&1; then md5 -q "$1"; else md5sum "$1" | cut -d' ' -f1; fi; }
LOCAL_MANIFEST=$(for f in $SONAME_FILES; do echo "$f $(md5_of "$INSTALL_DIR/lib/$f")"; done
                 for f in ffmpeg ffprobe; do echo "$f $(md5_of "$INSTALL_DIR/bin/$f")"; done)
LOCAL_MANIFEST_MD5=$(echo "$LOCAL_MANIFEST" | (md5 -q 2>/dev/null || md5sum | cut -d' ' -f1))
# 这块板子的 adbd 不把板子上命令的退出码传回来（2026-11-18 day8 实测），所以都是比较输出的文字
BOARD_MANIFEST_MD5=$($ADB shell "cat $BOARD_DIR/.manifest_md5 2>/dev/null" < /dev/null | tr -d '\r')
if [ "$LOCAL_MANIFEST_MD5" = "$BOARD_MANIFEST_MD5" ]; then
    echo "=== 板子上的 FFmpeg（$BOARD_DIR）已是最新，跳过推送 ==="
    exit 0
fi

echo "=== 推送 FFmpeg / OpenSSL / x264 到 $BOARD_DIR（带调试符号，USB 要几十秒） ==="
$ADB shell "mkdir -p $BOARD_DIR/lib $BOARD_DIR/bin" < /dev/null || exit 1
for f in $SONAME_FILES; do
    $ADB push "$INSTALL_DIR/lib/$f" "$BOARD_DIR/lib/$f" >/dev/null || exit 1
    echo "  lib/$f"
done
for f in ffmpeg ffprobe; do
    $ADB push "$INSTALL_DIR/bin/$f" "$BOARD_DIR/bin/$f" >/dev/null || exit 1
    echo "  bin/$f"
done
$ADB shell "chmod +x $BOARD_DIR/bin/ffmpeg $BOARD_DIR/bin/ffprobe && echo $LOCAL_MANIFEST_MD5 > $BOARD_DIR/.manifest_md5" < /dev/null
echo "=== 完成。板子上验证：$BOARD_DIR/bin/ffmpeg -hide_banner -encoders | grep rkmpp ==="
