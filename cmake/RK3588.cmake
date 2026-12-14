# RK3588 交叉编译时，主程序和单元测试共用的编译 / 链接设置。CMakeLists.txt 在 CMAKE_CROSSCOMPILING 时 include 本文件，
# 然后对每个可执行程序调用 rambos_apply_rk3588(目标名)。
#
# 解决的问题（都是 2026-12-14 编 FFmpeg 时实测出来的，程序本身同样会遇到）：
#   1. 板子 rootfs 是 glibc 2.37，sysroot 是 2.38：
#      - fmod / fmodf 默认绑到 GLIBC_2.38 → scripts/rk3588/glibc237_compat.h（-include，.symver 绑回 GLIBC_2.17）
#      - g++ 默认定义 _GNU_SOURCE，strtol / sscanf 会被重定向到 2.38 才有的 __isoc23_* →
#        scripts/rk3588/glibc237_isoc23_shim.c（自己实现这些函数，hidden，不导出）
#   2. 库目录：
#      - 运行时：rpath 写成板子上的 /userdata/ffmpeg-rk/lib（自己的 FFmpeg / OpenSSL / x264）和
#        /userdata/mpp_build/lib（自己编的新版 MPP，板子 /usr/lib 里出厂的太旧）；
#        SKIP_BUILD_RPATH：不把 Mac 上的 ~/rk-toolchain/ffmpeg-rk7/lib 写进 rpath，板子上没有这个路径
#      - 链接时：libavcodec 依赖 libx264.so.165、libavformat 依赖 libssl.so.3，它们在 FFMPEG_LIBRARY_DIR 里，
#        -rpath-link 告诉链接器去那里找这些"库的依赖"（MPP / RGA / libdrm 在 sysroot 里，链接器自己能找到）

set(RK3588_SCRIPTS_DIR "${CMAKE_SOURCE_DIR}/scripts/rk3588")
set(RK3588_BOARD_RPATH "/userdata/ffmpeg-rk/lib:/userdata/mpp_build/lib")

# __isoc23_* 补丁：编成 OBJECT 库，链接进每个可执行程序。
# C_STANDARD 11 + C_EXTENSIONS OFF → -std=c11：不定义 _GNU_SOURCE，里面调用的 strtol / vsscanf 不会再被重定向
enable_language(C)
add_library(rambos_glibc237_shim OBJECT "${RK3588_SCRIPTS_DIR}/glibc237_isoc23_shim.c")
set_target_properties(rambos_glibc237_shim PROPERTIES
    C_STANDARD 11
    C_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON)

# 给一个可执行程序加上 RK3588 板子需要的编译 / 链接设置
function(rambos_apply_rk3588 targetName)
    target_compile_options(${targetName} PRIVATE
        "SHELL:-include ${RK3588_SCRIPTS_DIR}/glibc237_compat.h")
    target_sources(${targetName} PRIVATE $<TARGET_OBJECTS:rambos_glibc237_shim>)
    set_target_properties(${targetName} PROPERTIES SKIP_BUILD_RPATH ON)
    target_link_options(${targetName} PRIVATE
        "-Wl,-rpath,${RK3588_BOARD_RPATH}"
        "-Wl,-rpath-link,${FFMPEG_LIBRARY_DIR}")
endfunction()
