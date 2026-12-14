#!/bin/sh
# 交叉编译 FFmpeg 时用的 pkg-config（build_ffmpeg_rk.sh 通过 --pkg-config 传给 FFmpeg configure）。
#
# 为什么要它：工具链自带的 pkg-config 设置了 PKG_CONFIG_SYSROOT_DIR=sysroot，会给所有 -I / -L 路径前面加上 sysroot。
#   sysroot 里的库（MPP、RGA、libdrm、zlib）需要这样；但我们自己编的 OpenSSL 3 和 x264 装在 sysroot 外面
#   （RK_DEPS_PREFIX），再加前缀就变成 sysroot/Users/dev/... 这种不存在的路径（2026-12-14 实测）。
#
# 做法：查询的包名里有自己编的库（openssl / libssl / libcrypto / x264）时，只在 RK_DEPS_PREFIX 里找、不加 sysroot 前缀；
#   其余包交给工具链原来的 pkg-config。FFmpeg configure 每次只查一个包，不会出现两类混在一次查询里的情况。
#   注意：sysroot 里也有 OpenSSL 1.1.1 和 x264 161，必须确保这几个名字不会落到工具链 pkg-config 上。
#
# 需要的环境变量（build_ffmpeg_rk.sh 会设置）：
#   RK_TOOLCHAIN_ROOT  正点原子工具链根目录
#   RK_DEPS_PREFIX     自己编的 OpenSSL / x264 的安装目录（里面有 lib/pkgconfig）

case " $* " in
    *openssl*|*libssl*|*libcrypto*|*x264*)
        PKG_CONFIG_LIBDIR="$RK_DEPS_PREFIX/lib/pkgconfig" \
            exec "$RK_TOOLCHAIN_ROOT/bin/pkgconf" "$@"
        ;;
esac
exec "$RK_TOOLCHAIN_ROOT/bin/pkg-config" "$@"
