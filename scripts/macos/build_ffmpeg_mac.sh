#!/bin/bash
# 在 Mac（Apple Silicon）上编译 FFmpeg 7.0，给 Mac 原生版 RambosPlayer 用。
#
# 编什么、为什么：
#   - 源码用 third_lib/ffmpeg-rockchip 的 7.0 分支（FFmpeg 7.0.2 + Rockchip 补丁），和 RK3588 板子上是同一份代码、同一个版本，
#     两边行为一致；Mac 上不开 rkmpp / rkrga（那是板子专用的），改开 VideoToolbox（Apple 硬解 / 硬编）和 AudioToolbox。
#   - 不直接用 Homebrew 的 ffmpeg：brew 只有 8.x（删了部分旧 API）和 ffmpeg@5，都和板子的 7.0 对不上。
#   - x264 / OpenSSL 3 / SRT 用 Homebrew 现成的（brew install x264 openssl@3 srt nasm pkg-config）：
#       x264      软件 H.264 编码（推流 / 导出）
#       OpenSSL 3 https / rtmps（OpenSSL 3 是 Apache 2.0，配合 --enable-version3 可以和 GPL 一起用，项目可开源）
#       SRT       srt:// 推流 / 拉流（板子上没有，Mac 上支持）
#
# 用法：scripts/macos/build_ffmpeg_mac.sh          （约 5～10 分钟；已编好就跳过，CLEAN=1 重编）
# 可选环境变量：
#   THIRD_LIB_DIR     源码仓库所在目录（默认 ~/Documents/AV/third_lib）
#   FFMPEG_REF        ffmpeg-rockchip 导出哪个分支 / 提交（默认 origin/7.0）
#   FFMPEG_MAC_ROOT   源码和安装目录的上级（默认 ~/mac-deps）
#   CLEAN=1           删掉旧的源码和安装目录，全部重编
#
# 产物：$FFMPEG_MAC_ROOT/ffmpeg7/{include,lib,bin}，RambosPlayer 的 CMake（preset mac）默认就找这里。

set -e

: "${THIRD_LIB_DIR:=$HOME/Documents/AV/third_lib}"
: "${FFMPEG_REF:=origin/7.0}"
: "${FFMPEG_MAC_ROOT:=$HOME/mac-deps}"

SOURCE_DIR=$FFMPEG_MAC_ROOT/ffmpeg7-src
INSTALL_DIR=$FFMPEG_MAC_ROOT/ffmpeg7
JOBS=$(sysctl -n hw.ncpu)

if [ "$(uname -s)" != "Darwin" ]; then
    echo "这个脚本只在 macOS 上用；RK3588 用 scripts/rk3588/build_ffmpeg_rk.sh" >&2
    exit 1
fi

# ---------------- 依赖检查 ----------------
for formula in x264 openssl@3 srt nasm pkg-config; do
    if ! brew list --versions "$formula" > /dev/null 2>&1; then
        echo "缺少 Homebrew 依赖 $formula，先执行：brew install x264 openssl@3 srt nasm pkg-config" >&2
        exit 1
    fi
done
BREW_PREFIX=$(brew --prefix)
# 只把需要的几个库的 .pc 放进 PKG_CONFIG_PATH，避免 configure 顺手找到 brew 里别的库（比如 ffmpeg@5 的 libav*）
export PKG_CONFIG_PATH="$BREW_PREFIX/opt/x264/lib/pkgconfig:$BREW_PREFIX/opt/openssl@3/lib/pkgconfig:$BREW_PREFIX/opt/srt/lib/pkgconfig"
# ~/.zshrc 里可能设了别的 LDFLAGS / CPPFLAGS（比如旧的 Qt 路径），会混进 FFmpeg 的 configure，清掉
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS

if [ "${CLEAN:-0}" = "1" ]; then
    rm -rf "$SOURCE_DIR" "$INSTALL_DIR"
fi

if [ -f "$INSTALL_DIR/lib/libavcodec.dylib" ] && [ "${CLEAN:-0}" != "1" ]; then
    echo "=== FFmpeg 已编好：$INSTALL_DIR（CLEAN=1 重编）==="
else
    # ---------------- 导出干净源码（git archive 只读快照：不切换仓库分支，也不受工作区修改影响）----------------
    echo "=== 导出 ffmpeg-rockchip $FFMPEG_REF → $SOURCE_DIR ==="
    rm -rf "$SOURCE_DIR"
    mkdir -p "$SOURCE_DIR"
    git -C "$THIRD_LIB_DIR/ffmpeg-rockchip" archive "$FFMPEG_REF" | tar -x -C "$SOURCE_DIR"

    cd "$SOURCE_DIR"
    echo "=== configure ==="
    ./configure \
        --prefix="$INSTALL_DIR" \
        --enable-shared --disable-static \
        --enable-gpl --enable-version3 \
        --enable-videotoolbox --enable-audiotoolbox \
        --enable-libx264 \
        --enable-openssl \
        --enable-libsrt \
        --disable-ffplay --disable-doc \
        --enable-debug=3 --disable-stripping \
        --extra-cflags="-I$BREW_PREFIX/opt/x264/include -I$BREW_PREFIX/opt/openssl@3/include -I$BREW_PREFIX/opt/srt/include" \
        --extra-ldflags="-L$BREW_PREFIX/opt/x264/lib -L$BREW_PREFIX/opt/openssl@3/lib -L$BREW_PREFIX/opt/srt/lib"

    echo "=== make -j$JOBS ==="
    make -j"$JOBS"
    make install
fi

# ---------------- 检查 ----------------
FF="$INSTALL_DIR/bin/ffmpeg"
echo "=== 检查 ==="
"$FF" -hide_banner -version | head -1
fail=0
for item in "encoders:libx264" "encoders:h264_videotoolbox" "decoders:h264" "protocols:https" "protocols:rtmps" "protocols:srt"; do
    kind=${item%%:*}
    name=${item#*:}
    if "$FF" -hide_banner -"$kind" 2>/dev/null | grep -qw "$name"; then
        echo "  OK  $kind $name"
    else
        echo "  缺  $kind $name"
        fail=1
    fi
done
if "$FF" -hide_banner -hwaccels 2>/dev/null | grep -qw videotoolbox; then
    echo "  OK  hwaccel videotoolbox"
else
    echo "  缺  hwaccel videotoolbox"
    fail=1
fi
[ "$fail" = "0" ] || { echo "有组件没编进去，检查上面的 configure 输出" >&2; exit 1; }
echo "=== 完成：$INSTALL_DIR ==="
