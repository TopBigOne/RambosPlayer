#!/bin/sh
# 交叉编译 RambosPlayer，通过 USB（adb）推到 RK3588 板子上运行。不走网络，不需要板子 IP。
# 替代以前 Firefly 板子用的 deploy-arm64.sh（ssh + scp）。Mac 和 Linux 主机都能用。
#
# 用法：
#   scripts/rk3588/run_on_board.sh [程序参数...]        编译 → 推送 → 在板子屏幕上运行 RambosPlayer
#   scripts/rk3588/run_on_board.sh --deploy-only        编译 → 推送，不运行
#   scripts/rk3588/run_on_board.sh --test TstFrameQueue 编译并推送单元测试，在板子上运行（QT_QPA_PLATFORM=offscreen）
#   scripts/rk3588/run_on_board.sh --test all           依次运行全部单元测试
# 可选环境变量：
#   NO_BUILD=1          跳过编译，直接推送已有的产物
#   ADB=/path/to/adb    adb 不在 PATH 里时指定
#   ADB_SERIAL=xxxx     同时连了多台 adb 设备（比如还插着手机）时，指定板子的序列号（adb devices 第一列）
#
# 板子上的布局（/userdata 重启不会清空）：
#   /userdata/rambos/RambosPlayer、mpegts.min.js、flv.min.js、logs/（程序日志 rambos_*.log）
#   /userdata/rambos/tests/Tst*、tests/data/（单元测试和测试视频）
#   /userdata/ffmpeg-rk/lib、bin（push_ffmpeg_rk_to_board.sh 推的 FFmpeg / OpenSSL / x264）

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR=$PROJECT_DIR/build-rk3588
BOARD_DIR=/userdata/rambos

# 板子上运行要的环境变量（day7 实测：weston 的 socket 是 /var/run/wayland-0）：
#   XDG_RUNTIME_DIR、WAYLAND_DISPLAY  连板子桌面 weston
#   QT_QPA_PLATFORM=wayland            Qt 用 Wayland 显示（板子 Qt 5.15.8 带 libqwayland-egl.so）
# 程序和 FFmpeg 的库目录已经用 rpath 写进文件，不需要 LD_LIBRARY_PATH
BOARD_GUI_ENV="XDG_RUNTIME_DIR=/var/run WAYLAND_DISPLAY=wayland-0 QT_QPA_PLATFORM=wayland"
# 单元测试不需要屏幕（QtTest 程序），用 offscreen 平台，weston 没开也能跑
BOARD_TEST_ENV="QT_QPA_PLATFORM=offscreen"

MODE=run
TEST_NAME=
case "$1" in
    --deploy-only) MODE=deploy; shift ;;
    --test)        MODE=test; TEST_NAME=$2; shift 2
                   if [ -z "$TEST_NAME" ]; then echo "用法：$0 --test <TstXxx|all>" >&2; exit 1; fi ;;
esac

# ---------------- 第 1 步 编译 ----------------
if [ "$(uname -s)" = "Darwin" ]; then PRESET=rk3588-mac; else PRESET=rk3588-linux; fi
if [ "$NO_BUILD" != "1" ]; then
    cd "$PROJECT_DIR" || exit 1
    if [ ! -f "$BUILD_DIR/CMakeCache.txt" ]; then
        cmake --preset "$PRESET" || exit 1
    fi
    if [ "$MODE" = "test" ]; then
        # 测试是 EXCLUDE_FROM_ALL，要按目标名单独编
        if [ "$TEST_NAME" = "all" ]; then
            # ctest -N 只列出 configure 时真正注册了的测试（tests/CMakeLists.txt 里被跳过的不会出现），不运行
            TEST_TARGETS=$(ctest --test-dir "$BUILD_DIR" -N | sed -n 's/^ *Test *#[0-9]*: *//p')
        else
            TEST_TARGETS=$TEST_NAME
        fi
        # shellcheck disable=SC2086
        cmake --build --preset "$PRESET" --target $TEST_TARGETS || exit 1
    else
        cmake --build --preset "$PRESET" --target RambosPlayer || exit 1
    fi
fi

# ---------------- 第 2 步 确认连的是板子 ----------------
# ADB_BIN 是 adb 程序本身（传给 push_ffmpeg_rk_to_board.sh，它自己会按 ADB_SERIAL 加 -s）；ADB 是本脚本用的完整命令
ADB_BIN=$ADB
if [ -z "$ADB_BIN" ]; then
    if command -v adb >/dev/null 2>&1; then
        ADB_BIN=adb
    elif [ -x "$HOME/Documents/Android_Env/sdk/platform-tools/adb" ]; then
        ADB_BIN="$HOME/Documents/Android_Env/sdk/platform-tools/adb"
    else
        echo "找不到 adb（Ubuntu: sudo apt install adb；或设置 ADB=adb的路径）" >&2
        exit 1
    fi
fi
ADB=$ADB_BIN
if [ -n "$ADB_SERIAL" ]; then
    ADB="$ADB_BIN -s $ADB_SERIAL"
fi
$ADB start-server >/dev/null 2>&1
if ! $ADB get-state >/dev/null 2>&1; then
    echo "adb 没找到板子。检查：板子开机了吗？OTG 线（TypeC0 口）插好了吗？执行 adb devices 看看" >&2
    exit 1
fi
# 只连着手机时 get-state 也会成功，靠 MPP 设备节点确认是 RK 板子（adbd 不回传退出码，所以看输出文字）
if [ "$($ADB shell "test -e /dev/mpp_service && echo yes" < /dev/null | tr -d '\r')" != "yes" ]; then
    echo "adb 连着的设备上没有 /dev/mpp_service，不是 RK3588 板子。用 ADB_SERIAL=板子序列号 指定（adb devices 看）" >&2
    exit 1
fi

# ---------------- 第 3 步 FFmpeg 库（板子上已是最新就跳过）----------------
ADB="$ADB_BIN" ADB_SERIAL="$ADB_SERIAL" "$SCRIPT_DIR/push_ffmpeg_rk_to_board.sh" || exit 1

# ---------------- 第 4 步 推送程序 ----------------
# 所有 adb shell 都加 < /dev/null：不让 adb 读终端输入
$ADB shell "mkdir -p $BOARD_DIR/logs $BOARD_DIR/tests" < /dev/null || exit 1
if [ "$MODE" = "test" ]; then
    $ADB push "$PROJECT_DIR/tests/data" "$BOARD_DIR/tests/" >/dev/null || exit 1
    for testName in $TEST_TARGETS; do
        $ADB push "$BUILD_DIR/tests/$testName" "$BOARD_DIR/tests/$testName" >/dev/null || exit 1
        $ADB shell "chmod +x $BOARD_DIR/tests/$testName" < /dev/null
    done
else
    for f in RambosPlayer mpegts.min.js flv.min.js; do
        $ADB push "$BUILD_DIR/$f" "$BOARD_DIR/$f" >/dev/null || exit 1
    done
    $ADB shell "chmod +x $BOARD_DIR/RambosPlayer" < /dev/null
fi
echo "=== 已推送到板子 $BOARD_DIR ==="

# ---------------- 第 5 步 运行 ----------------
case "$MODE" in
    deploy)
        echo "板子上手动运行：cd $BOARD_DIR && $BOARD_GUI_ENV ./RambosPlayer"
        ;;
    test)
        # 测试里写的是相对路径 tests/data/sample.mp4（相对于仓库根目录），所以在 $BOARD_DIR 下运行；
        # tst_thumbnailextractor 用的是 data/sample.mp4，再建一个 data 软链接
        $ADB shell "cd $BOARD_DIR && ln -sfn tests/data data" < /dev/null
        for testName in $TEST_TARGETS; do
            echo "=== 板子上运行 $testName ==="
            $ADB shell "cd $BOARD_DIR && $BOARD_TEST_ENV ./tests/$testName" < /dev/null
        done
        ;;
    run)
        # 要有 weston，窗口才有地方显示。pidof 找不到时什么都不输出（板子 adbd 不回传退出码）
        if [ -z "$($ADB shell "pidof weston" < /dev/null | tr -d '\r')" ]; then
            echo "板子上的 weston（桌面）没在运行，窗口没地方显示。先在板子上执行 /etc/init.d/S49weston start 或重启板子" >&2
            exit 1
        fi
        echo "=== 板子上运行 $BOARD_DIR/RambosPlayer $* （日志：$BOARD_DIR/logs/）==="
        exec $ADB shell "cd $BOARD_DIR && $BOARD_GUI_ENV ./RambosPlayer $*" < /dev/null
        ;;
esac
