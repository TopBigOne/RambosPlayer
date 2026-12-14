/*
 * 给板子 glibc 2.37 补上 glibc 2.38 新增的 __isoc23_* 函数（链接进每个库 / 程序，不导出）。
 *
 * 问题（2026-12-14 编 FFmpeg / OpenSSL / x264 时 objdump 实测）：
 *   工具链 sysroot 的 glibc 是 2.38。源文件定义了 _GNU_SOURCE（或用 C2X 标准）时，<stdlib.h> / <stdio.h>
 *   会把 strtol、sscanf 等重定向到 2.38 新增的 __isoc23_strtol@GLIBC_2.38、__isoc23_sscanf@GLIBC_2.38
 *   （C23 让这些函数支持 0b 二进制前缀）。板子上是 glibc 2.37，没有这些符号，程序一加载就报
 *   "version `GLIBC_2.38' not found"。
 *   这次查到的：libavutil、libcrypto → __isoc23_strtol；libx264 → __isoc23_sscanf、__isoc23_strtol。
 *
 * 为什么不用 .symver（glibc237_compat.h 对 fmod 的做法）：fmod 在老 glibc 里有旧版本可以绑定，
 *   __isoc23_* 是 2.38 才有的新函数，老版本里根本不存在，没有可绑的。
 * 为什么不在 -include 的头文件里提前 #include <features.h> 关掉重定向：FFmpeg 等 C 代码会在包含系统头文件之前
 *   自己定义 _XOPEN_SOURCE / _GNU_SOURCE，提前包含 features.h 会把特性宏定死，导致部分声明缺失。
 *
 * 做法：这里自己实现这些函数，内部转调普通的 strtol / vsscanf（本文件不定义 _GNU_SOURCE，所以这些调用不会再被重定向）。
 *   hidden 可见性：每个库里各有一份，只给库自己内部用，不会导出、不会和别的库冲突。
 *   区别只是不支持 C23 的 0b 二进制前缀，这些库都不依赖它。
 *
 * 用法：build_ffmpeg_rk.sh 用交叉编译器编成 glibc237_isoc23_shim.o（-fPIC），加到 OpenSSL / x264 / FFmpeg 的链接参数里。
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define SHIM_HIDDEN __attribute__((visibility("hidden")))

/* strtol 一族：参数和返回值与普通版本完全相同 */
SHIM_HIDDEN long __isoc23_strtol(const char* text, char** endPtr, int base) {
    return strtol(text, endPtr, base);
}

SHIM_HIDDEN unsigned long __isoc23_strtoul(const char* text, char** endPtr, int base) {
    return strtoul(text, endPtr, base);
}

SHIM_HIDDEN long long __isoc23_strtoll(const char* text, char** endPtr, int base) {
    return strtoll(text, endPtr, base);
}

SHIM_HIDDEN unsigned long long __isoc23_strtoull(const char* text, char** endPtr, int base) {
    return strtoull(text, endPtr, base);
}

/* scanf 一族：可变参数版本转成 va_list 版本 */
SHIM_HIDDEN int __isoc23_vsscanf(const char* text, const char* format, va_list args) {
    return vsscanf(text, format, args);
}

SHIM_HIDDEN int __isoc23_sscanf(const char* text, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int result = vsscanf(text, format, args);
    va_end(args);
    return result;
}

SHIM_HIDDEN int __isoc23_vfscanf(FILE* stream, const char* format, va_list args) {
    return vfscanf(stream, format, args);
}

SHIM_HIDDEN int __isoc23_fscanf(FILE* stream, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int result = vfscanf(stream, format, args);
    va_end(args);
    return result;
}
