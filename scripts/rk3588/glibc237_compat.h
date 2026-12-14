/*
 * 让交叉编译出来的代码能在 ATK-DLRK3588 板子的 glibc 2.37 上运行。
 *
 * 问题：板子 rootfs 是 glibc 2.37，工具链 sysroot 里的 glibc >= 2.38。glibc 2.38 给 fmod / fmodf
 *   加了新的符号版本（fmod@GLIBC_2.38），链接时默认绑到最新版本，板子上运行会报：
 *     /lib/libm.so.6: version `GLIBC_2.38' not found
 *   sysroot 的 libm.so.6 里同时有 GLIBC_2.17 和 GLIBC_2.38 两个版本，GLIBC_2.17 是 aarch64 最早的版本，板子上一定有。
 *
 * 办法：.symver 让本文件里引用的 fmod / fmodf 绑到 GLIBC_2.17 版本。
 *   用 -include 本文件 加到每个 C 文件最前面（见 build_ffmpeg_rk.sh 的 --extra-cflags）。
 *
 * 注意：这里故意不 #include <features.h>。FFmpeg 的源文件会在包含系统头文件之前自己定义 _GNU_SOURCE /
 *   _XOPEN_SOURCE 等特性宏，提前包含 features.h 会把这些宏"定死"成默认值，导致部分声明缺失。
 *
 * 来源：rk_work/1_base_work/day9_mpp_ffplayer/glibc237_fmod_compat.h（2026-11-19 上板实测有效）。
 */
#ifndef RAMBOS_GLIBC237_COMPAT_H
#define RAMBOS_GLIBC237_COMPAT_H

/* FFmpeg 的 aarch64 汇编文件（.S）也会经过预处理器，汇编里不能出现 C 的 __asm__ 语句 */
#ifndef __ASSEMBLER__
__asm__(".symver fmod,fmod@GLIBC_2.17");
__asm__(".symver fmodf,fmodf@GLIBC_2.17");
#endif

#endif
