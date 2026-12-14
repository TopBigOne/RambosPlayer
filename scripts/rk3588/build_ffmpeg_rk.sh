#!/bin/bash
# 用正点原子 ATK-DLRK3588 工具链交叉编译 ffmpeg-rockchip（7.0 分支）及其依赖 OpenSSL 3、x264，给板子上的 RambosPlayer 用。
#
# 编什么、为什么：
#   - ffmpeg-rockchip 7.0：上游 FFmpeg 没有 Rockchip 硬编码，ffmpeg-rockchip 提供
#       硬解码 h264_rkmpp / hevc_rkmpp / vp9_rkmpp / av1_rkmpp ...（输出 DRM_PRIME 帧）
#       硬编码 h264_rkmpp / hevc_rkmpp / mjpeg_rkmpp
#       RGA 滤镜 scale_rkrga / vpp_rkrga / overlay_rkrga
#     用 7.0：RambosPlayer 适配过 FFmpeg 7.0 接口（LIBAVFORMAT_VERSION_MAJOR >= 61），Windows 上 vcpkg 也是 7.x。
#   - OpenSSL 3.5（LTS）：https / rtmps 要用。sysroot 里只有 OpenSSL 1.1.1，FFmpeg 规定 1.1.1 + GPL 必须 --enable-nonfree
#     （产物不可分发）；OpenSSL 3 是 Apache 2.0，加 --enable-version3 就能和 GPL 一起用，整个项目可以开源。
#   - x264：软件 H.264 编码（rkmpp 编码不可用时的后备）。自己编，不依赖板子 rootfs 里有没有 libx264。
#   所有产物装进同一个目录，板子上整个 lib 目录一起推送，库之间靠 rpath 互相找到。
#
# 同一个脚本两处都能用：
#   - Mac：第 1 步在 Mac 上导出源码，后面自动转到 OrbStack 的 rk-dev（x86_64 Ubuntu）里编译
#   - 家里的 Linux 主机（x86_64）：直接编译，工具链默认 /opt/atk-dlrk3588-toolchain
#
# 用法：scripts/rk3588/build_ffmpeg_rk.sh          （全部重编大约 20～30 分钟；已编好的部分会跳过）
# 可选环境变量：
#   THIRD_LIB_DIR      本机源码仓库所在目录（默认 ~/Documents/AV/third_lib，里面有 ffmpeg-rockchip、openssl、x264）
#   FFMPEG_RK_REF      ffmpeg-rockchip 导出哪个分支 / 提交（默认 origin/7.0）
#   OPENSSL_REF        openssl 导出哪个 tag（默认 openssl-3.5.6）
#   X264_REF           x264 导出哪个分支 / 提交（默认 HEAD，即本地 master）
#   RK_TOOLCHAIN_ROOT  正点原子工具链根目录（Mac 默认 ~/rk-toolchain/atk-dlrk3588-toolchain，Linux 默认 /opt/atk-dlrk3588-toolchain）
#   RK_WORK_ROOT       源码和安装目录的上级（默认 ~/rk-toolchain）
#   CLEAN=1            删掉旧的编译目录和安装目录，全部重编
#
# 产物：$RK_WORK_ROOT/ffmpeg-rk7/{include,lib,bin}
#   板子上放 /userdata/ffmpeg-rk/lib 和 /userdata/ffmpeg-rk/bin（push_ffmpeg_rk_to_board.sh），
#   所有 .so 和 ffmpeg / ffprobe 的 rpath 都是 /userdata/ffmpeg-rk/lib:/userdata/mpp_build/lib。

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

# ---------------- 路径（第一次调用时确定，转到 rk-dev 时原样传进去）----------------
if [ "$(uname -s)" = "Darwin" ]; then
    : "${RK_TOOLCHAIN_ROOT:=$HOME/rk-toolchain/atk-dlrk3588-toolchain}"
else
    : "${RK_TOOLCHAIN_ROOT:=/opt/atk-dlrk3588-toolchain}"
fi
: "${THIRD_LIB_DIR:=$HOME/Documents/AV/third_lib}"
: "${FFMPEG_RK_REF:=origin/7.0}"
: "${OPENSSL_REF:=openssl-3.5.6}"
: "${X264_REF:=HEAD}"
: "${RK_WORK_ROOT:=$HOME/rk-toolchain}"

FFMPEG_RK_SOURCE_DIR=$RK_WORK_ROOT/ffmpeg-rk7-src
OPENSSL_SOURCE_DIR=$RK_WORK_ROOT/openssl-rk-src
X264_SOURCE_DIR=$RK_WORK_ROOT/x264-rk-src
INSTALL_DIR=$RK_WORK_ROOT/ffmpeg-rk7
RK_SYSROOT=$RK_TOOLCHAIN_ROOT/aarch64-buildroot-linux-gnu/sysroot
GLIBC_COMPAT_HEADER=$SCRIPT_DIR/glibc237_compat.h
CROSS_PREFIX=aarch64-buildroot-linux-gnu-
# 板子上的运行时库目录：自己的 FFmpeg / OpenSSL / x264 在前，自己编的新版 MPP 在后（板子 /usr/lib 里出厂的 MPP 太旧）
BOARD_RPATH=/userdata/ffmpeg-rk/lib:/userdata/mpp_build/lib

# 从本机 git 仓库导出一份干净源码（git archive 只读快照：不切换仓库分支、不受工作区里的修改和 Mac 编译产物影响）
# 参数：仓库目录 引用 目标目录
export_source() {
    local repoDir=$1 ref=$2 targetDir=$3
    if [ -f "$targetDir/SOURCE_COMMIT" ]; then
        return
    fi
    echo "==> 导出 $repoDir 的 $ref 到 $targetDir"
    rm -rf "$targetDir"
    mkdir -p "$targetDir"
    (cd "$repoDir" && git archive "$ref") | tar -x -C "$targetDir"
    (cd "$repoDir" && git rev-parse "$ref") > "$targetDir/SOURCE_COMMIT"
}

# ================= 宿主机部分：导出源码，Mac 上再转到 rk-dev =================
if [ "$1" != "--inside" ]; then
    if [ "$CLEAN" = "1" ]; then
        echo "==> CLEAN=1：删除旧的源码导出、编译目录和安装目录"
        rm -rf "$FFMPEG_RK_SOURCE_DIR" "$OPENSSL_SOURCE_DIR" "$X264_SOURCE_DIR" "$INSTALL_DIR"
    fi
    export_source "$THIRD_LIB_DIR/openssl" "$OPENSSL_REF" "$OPENSSL_SOURCE_DIR"
    export_source "$THIRD_LIB_DIR/x264" "$X264_REF" "$X264_SOURCE_DIR"
    export_source "$THIRD_LIB_DIR/ffmpeg-rockchip" "$FFMPEG_RK_REF" "$FFMPEG_RK_SOURCE_DIR"
    echo "==> 源码版本：OpenSSL $OPENSSL_REF / x264 $(cut -c1-10 "$X264_SOURCE_DIR/SOURCE_COMMIT") / FFmpeg $(cat "$FFMPEG_RK_SOURCE_DIR/RELEASE" 2>/dev/null)"

    # Mac 上的工具链是 x86_64 Linux 程序，转到 rk-dev 里执行本脚本的其余部分
    # （configure 要试编译几千次，直接在 rk-dev 里跑比经过 mac-bin 转发脚本快得多；/Users/dev 在 rk-dev 里路径相同）
    if [ "$(uname -s)" = "Darwin" ]; then
        exec orb -m rk-dev env \
            RK_TOOLCHAIN_ROOT="$RK_TOOLCHAIN_ROOT" THIRD_LIB_DIR="$THIRD_LIB_DIR" \
            FFMPEG_RK_REF="$FFMPEG_RK_REF" OPENSSL_REF="$OPENSSL_REF" X264_REF="$X264_REF" \
            RK_WORK_ROOT="$RK_WORK_ROOT" \
            bash "$SCRIPT_DIR/$(basename "$0")" --inside
    fi
fi

# ================= 编译部分（Linux：rk-dev 或家里的主机）=================
# 工具链 bin 放在 PATH 末尾：里面除了 aarch64-buildroot-linux-gnu-* 还有 Buildroot 的一堆主机工具（perl、awk、autoconf……），
# 其中 perl 的模块路径写死在正点原子的编译机上，放前面会盖住系统 perl，OpenSSL 的 Configure 直接报
# "Can't locate strict.pm"（2026-12-14 实测）。交叉编译工具都带前缀，不会和系统命令重名
export PATH=$PATH:$RK_TOOLCHAIN_ROOT/bin
JOBS=$(nproc)
mkdir -p "$INSTALL_DIR"

# ---------------- 第 1.5 步 glibc 2.38 → 2.37 的 __isoc23_* 补丁目标文件（原因见 glibc237_isoc23_shim.c）----------------
# -std=c11：不定义 _GNU_SOURCE，里面调用的 strtol / vsscanf 不会再被重定向到 __isoc23_*
# -fPIC：要链接进动态库
SHIM_OBJ=$RK_WORK_ROOT/glibc237_isoc23_shim.o
${CROSS_PREFIX}gcc -std=c11 -O2 -fPIC -c "$SCRIPT_DIR/glibc237_isoc23_shim.c" -o "$SHIM_OBJ"
if ${CROSS_PREFIX}nm "$SHIM_OBJ" | grep -q ' U __isoc23_'; then
    echo "$SHIM_OBJ 自己引用了 __isoc23_*，补丁无效" >&2
    exit 1
fi

# ---------------- 第 2 步 OpenSSL 3 ----------------
# Configure 参数：
#   linux-aarch64：目标平台；--cross-compile-prefix：gcc / ar 等加前缀（gcc 自带默认 sysroot，不用再传 --sysroot）
#   --libdir=lib：装到 lib 而不是 lib64，和 FFmpeg 放一起
#   --openssldir=/etc/ssl：板子上找 openssl.cnf / 证书的目录（和板子出厂 OpenSSL 1.1 一致）
#   shared：编 libssl.so.3 / libcrypto.so.3（soname 和板子出厂的 .so.1.1 不同，不会冲突）
#   no-tests no-docs：不编测试和文档
#   -Wl,-rpath,...：libssl 依赖 libcrypto，板子上在同一目录里找
#   CFLAGS 环境变量：-include glibc 2.37 兼容头（会替换 OpenSSL 默认的 -O3，所以这里自己写上 -O2）
#   LDFLAGS 环境变量：链接 __isoc23_* 补丁（libcrypto 用到了 __isoc23_strtol）
if [ ! -f "$INSTALL_DIR/lib/pkgconfig/openssl.pc" ]; then
    echo "==> 编译 OpenSSL"
    cd "$OPENSSL_SOURCE_DIR"
    CFLAGS="-O2 -g -include $GLIBC_COMPAT_HEADER" LDFLAGS="$SHIM_OBJ" ./Configure linux-aarch64 \
        --cross-compile-prefix=$CROSS_PREFIX \
        --prefix="$INSTALL_DIR" \
        --libdir=lib \
        --openssldir=/etc/ssl \
        shared no-tests no-docs \
        "-Wl,-rpath,$BOARD_RPATH"
    make -j"$JOBS" build_libs
    # install_dev：只装头文件、库和 .pc（不装 openssl 命令行和配置文件，板子上不需要）
    make install_dev
fi

# ---------------- 第 3 步 x264 ----------------
# configure 参数：
#   --host：目标平台；--cross-prefix：工具名前缀；--sysroot：头文件和库从板子 sysroot 找
#   --enable-shared --enable-pic：编 libx264.so（FFmpeg 是动态库，链接进来的代码必须是位置无关的）
#   --disable-cli：不编 x264 命令行
#   --disable-lavf --disable-swscale --disable-ffms：x264 自己不依赖 FFmpeg，避免和正在编的 FFmpeg 互相依赖
if [ ! -f "$INSTALL_DIR/lib/pkgconfig/x264.pc" ]; then
    echo "==> 编译 x264"
    cd "$X264_SOURCE_DIR"
    ./configure \
        --host=aarch64-linux \
        --cross-prefix=$CROSS_PREFIX \
        --sysroot="$RK_SYSROOT" \
        --prefix="$INSTALL_DIR" \
        --enable-shared \
        --enable-pic \
        --disable-cli \
        --disable-lavf \
        --disable-swscale \
        --disable-ffms \
        --extra-cflags="-include $GLIBC_COMPAT_HEADER" \
        --extra-ldflags="-Wl,-rpath,$BOARD_RPATH $SHIM_OBJ"
    make -j"$JOBS"
    # install-lib-dev：头文件 + x264.pc；install-lib-shared：libx264.so.<版本>
    make install-lib-dev install-lib-shared
fi

# ---------------- 第 4 步 FFmpeg ----------------
# configure 参数：
#   --enable-cross-compile --arch --target-os：目标 aarch64 Linux
#   --cross-prefix：gcc / ar / strip 等工具名的前缀（工具链 bin 已加进 PATH）
#   --sysroot：板子根文件系统的副本，MPP / RGA / libdrm 的头文件和库从这里找
#   --pkg-config：pkg-config-rk.sh。OpenSSL / x264 在 INSTALL_DIR 里找，其余在 sysroot 里找（原因见那个文件）
#                 rkmpp / rkrga 的检测只认 pkg-config：要求 rockchip_mpp >= 1.3.8，sysroot 里是 1.3.9
#   --enable-gpl：libx264 是 GPL
#   --enable-version3：rkmpp / rkrga 在 EXTERNAL_LIBRARY_VERSION3_LIST 里；OpenSSL 3 和 GPL 一起用也要求它
#   --disable-autodetect：不自动探测 sysroot 里的其他库，只打开下面明确写出来的，免得依赖板子上可能没有的库
#   --enable-rkmpp --enable-libdrm：MPP 硬编解码（rkmpp 强制要求 libdrm，解码输出 DRM_PRIME 帧）
#   --enable-rkrga：RGA 缩放 / 格式转换 / 叠加滤镜
#   --enable-libx264：软件 H.264 编码
#   --enable-openssl：https / rtmps / tls 协议
#   --enable-zlib：mov/mp4 压缩 moov 头、png 等要用
#   --disable-ffplay：要 SDL，板子上不需要；保留 ffmpeg / ffprobe 命令行，方便在板子上单独验证硬编解码
#   --enable-debug=3 --disable-stripping：保留调试符号，gdb 能进到 FFmpeg 函数里
#   --extra-cflags="-I... -include ..."：先找自己编的 OpenSSL 3 / x264 头文件（sysroot 里也有 1.1.1 / x264 161 的头文件），
#                                       每个 C 文件最前面先包含 glibc237_compat.h（板子 glibc 2.37）
#   --extra-ldflags="-L... -Wl,-rpath,..."：
#       -L 自己的库目录必须排在最前面：rga / mpp 的 pkg-config 会带进 -L sysroot/usr/lib，它排在前面时 -lx264 / -lssl
#          会链到 sysroot 里的 x264 161 / OpenSSL 1.1.1，和头文件版本对不上（2026-12-14 实测链接 ffmpeg 时报
#          undefined reference to x264_encoder_open_165）。LDFLAGS 在链接命令里排在所有 -l 之前
#       -rpath：把板子上的库目录写进 .so 和 ffmpeg/ffprobe，板子上不用设 LD_LIBRARY_PATH
#       $SHIM_OBJ：__isoc23_* 补丁（libavutil 用到了 __isoc23_strtol）
export RK_TOOLCHAIN_ROOT
export RK_DEPS_PREFIX=$INSTALL_DIR
FFMPEG_BUILD_DIR=$FFMPEG_RK_SOURCE_DIR/build-aarch64
if [ ! -f "$FFMPEG_BUILD_DIR/ffbuild/config.mak" ]; then
    echo "==> configure FFmpeg"
    rm -rf "$FFMPEG_BUILD_DIR"
    mkdir -p "$FFMPEG_BUILD_DIR"
    cd "$FFMPEG_BUILD_DIR"
    ../configure \
        --prefix="$INSTALL_DIR" \
        --enable-cross-compile \
        --arch=aarch64 \
        --target-os=linux \
        --cross-prefix=$CROSS_PREFIX \
        --sysroot="$RK_SYSROOT" \
        --pkg-config="$SCRIPT_DIR/pkg-config-rk.sh" \
        --enable-shared \
        --disable-static \
        --enable-gpl \
        --enable-version3 \
        --disable-autodetect \
        --enable-zlib \
        --enable-libdrm \
        --enable-rkmpp \
        --enable-rkrga \
        --enable-libx264 \
        --enable-openssl \
        --disable-ffplay \
        --disable-doc \
        --enable-debug=3 \
        --disable-stripping \
        --extra-cflags="-I$INSTALL_DIR/include -include $GLIBC_COMPAT_HEADER" \
        --extra-ldflags="-L$INSTALL_DIR/lib -Wl,-rpath,$BOARD_RPATH $SHIM_OBJ"
fi
echo "==> make FFmpeg"
cd "$FFMPEG_BUILD_DIR"
make -j"$JOBS"
make install

# ================= 第 5 步 检查 =================
OBJDUMP=${CROSS_PREFIX}objdump
# lib 下的真实 .so 文件（-type f 排除 libavcodec.so、libavcodec.so.61 这类软链接）+ 两个命令行程序
INSTALLED_FILES="$(find "$INSTALL_DIR/lib" -maxdepth 1 -type f -name '*.so*' | sort | tr '\n' ' ') $INSTALL_DIR/bin/ffmpeg $INSTALL_DIR/bin/ffprobe"

# 5.1 不能有板子 glibc 2.37 里没有的符号版本（GLIBC_2.38 及以上）
echo "==> 检查 GLIBC_2.38 依赖"
# shellcheck disable=SC2086
if $OBJDUMP -T $INSTALLED_FILES | grep -E 'GLIBC_2\.(3[89]|[4-9][0-9])'; then
    echo "上面这些符号需要 glibc >= 2.38，板子上运行会失败" >&2
    exit 1
fi

# 5.2 硬编解码器、RGA 滤镜、x264、TLS 都必须编进去了（configure 静默跳过时这里能发现）
echo "==> 检查编进去的组件"
CODEC_LIST=$FFMPEG_BUILD_DIR/libavcodec/codec_list.c
for name in h264_rkmpp_decoder hevc_rkmpp_decoder h264_rkmpp_encoder hevc_rkmpp_encoder libx264_encoder; do
    grep -q "ff_${name}" "$CODEC_LIST" || { echo "缺少 ${name}" >&2; exit 1; }
done
grep -q "ff_vf_scale_rkrga" "$FFMPEG_BUILD_DIR/libavfilter/filter_list.c" || { echo "缺少 scale_rkrga 滤镜" >&2; exit 1; }
for proto in https tls rtmps; do
    grep -q "ff_${proto}_protocol" "$FFMPEG_BUILD_DIR/libavformat/protocol_list.c" || { echo "缺少 ${proto} 协议" >&2; exit 1; }
done
grep -oE "ff_[a-z0-9_]+_rkmpp_(decoder|encoder)" "$CODEC_LIST" | sed 's/^ff_/  /'
grep -oE "ff_vf_[a-z_]+_rkrga" "$FFMPEG_BUILD_DIR/libavfilter/filter_list.c" | sed 's/^ff_vf_/  滤镜 /'
echo "  libx264_encoder；协议 https / tls / rtmps"

# 5.3 必须链到自己编的 x264 / OpenSSL 3，不能是 sysroot 里的 x264 161 / OpenSSL 1.1.1
echo "==> 检查链接的是自己编的 x264 / OpenSSL"
X264_SONAME=$(cd "$INSTALL_DIR/lib" && ls | grep -E '^libx264\.so\.[0-9]+$')
$OBJDUMP -p "$INSTALL_DIR"/lib/libavcodec.so.*.*.* | grep -q "NEEDED *$X264_SONAME" \
    || { echo "libavcodec 没有链到 $X264_SONAME" >&2; exit 1; }
$OBJDUMP -p "$INSTALL_DIR"/lib/libavformat.so.*.*.* | grep -q "NEEDED *libssl.so.3" \
    || { echo "libavformat 没有链到 libssl.so.3" >&2; exit 1; }
echo "  libavcodec → $X264_SONAME，libavformat → libssl.so.3"

# 5.4 运行时依赖：板子上必须都能找到（自己目录里的 + 板子 rootfs 里的）
echo "==> 外部依赖（NEEDED，去掉自己目录里有的）"
# shellcheck disable=SC2086
$OBJDUMP -p $INSTALLED_FILES | awk '/NEEDED/{print $2}' | sort -u | while read -r lib; do
    if [ ! -e "$INSTALL_DIR/lib/$lib" ]; then echo "  $lib"; fi
done
echo "==> rpath：$($OBJDUMP -p "$INSTALL_DIR"/lib/libavcodec.so.*.*.* | awk '/RUNPATH|RPATH/{print $2}')"

echo "==> 完成，安装在 $INSTALL_DIR"
