# RK3588（正点原子 ATK-DLRK3588，Linux 5.10 Buildroot）交叉编译工具链文件。
#
# 同一个文件两种主机都能用（CMakePresets.json 里的 rk3588-mac / rk3588-linux 两个 preset 都指向它）：
#   - Mac：工具链是 x86_64 Linux 程序，Mac 不能直接运行。编译器和 Qt 的 moc/uic/rcc 用 RK_WRAPPER_DIR 下的转发脚本，
#          转到 OrbStack 的 rk-dev（x86_64 Ubuntu）里执行；/Users/dev 在 rk-dev 里路径相同，源码和输出路径不用转换。
#          转发脚本见 ~/rk-toolchain/mac-bin/rk-tool-wrapper（每个工具名一个软链接）。
#   - Linux（家里的 x86_64 主机）：直接用工具链 bin 下的程序。
#
# 可在 preset 或命令行用 -D 覆盖：
#   RK_TOOLCHAIN_ROOT  正点原子工具链根目录（Mac 默认 ~/rk-toolchain/atk-dlrk3588-toolchain，Linux 默认 /opt/atk-dlrk3588-toolchain）
#   RK_WRAPPER_DIR     Mac 上转发脚本目录（默认 ~/rk-toolchain/mac-bin）

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# 清掉给主机编译用的环境变量：CMake 会把 CFLAGS / CXXFLAGS / LDFLAGS 读进 CMAKE_*_FLAGS 的初始值。
# 例如 Mac 的 ~/.zshrc 设了 LDFLAGS=-L/Users/dev/Qt/6.9.1/macos/lib（Mac 版 Qt6），不清掉的话交叉编译的链接参数里
# 会混进 Mac 的库目录（2026-12-14 实测 CMAKE_EXE_LINKER_FLAGS 里出现了它）。只影响本次 cmake 进程，不改 shell 环境
foreach (hostFlagVariable CFLAGS CXXFLAGS CPPFLAGS LDFLAGS LIBRARY_PATH CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH)
    unset(ENV{${hostFlagVariable}})
endforeach ()

# CMake 会把工具链文件读好几遍（try_compile 时也会），只有第一遍能看到 -D 传进来的 cache 变量。
# 写进 CMAKE_TRY_COMPILE_PLATFORM_VARIABLES，后面几遍才拿得到同样的值
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES RK_TOOLCHAIN_ROOT RK_WRAPPER_DIR)

if (CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(RK_TOOLCHAIN_ROOT "$ENV{HOME}/rk-toolchain/atk-dlrk3588-toolchain" CACHE PATH "正点原子工具链根目录")
    set(RK_WRAPPER_DIR    "$ENV{HOME}/rk-toolchain/mac-bin" CACHE PATH "Mac 上转发到 rk-dev 的脚本目录")
    set(RK_TOOL_DIR       "${RK_WRAPPER_DIR}")
else ()
    set(RK_TOOLCHAIN_ROOT "/opt/atk-dlrk3588-toolchain" CACHE PATH "正点原子工具链根目录")
    set(RK_TOOL_DIR       "${RK_TOOLCHAIN_ROOT}/bin")
endif ()

set(RK_PREFIX aarch64-buildroot-linux-gnu-)

set(CMAKE_C_COMPILER   ${RK_TOOL_DIR}/${RK_PREFIX}gcc)
set(CMAKE_CXX_COMPILER ${RK_TOOL_DIR}/${RK_PREFIX}g++)
set(CMAKE_AR           ${RK_TOOL_DIR}/${RK_PREFIX}ar      CACHE FILEPATH "")
set(CMAKE_RANLIB       ${RK_TOOL_DIR}/${RK_PREFIX}ranlib  CACHE FILEPATH "")
set(CMAKE_STRIP        ${RK_TOOL_DIR}/${RK_PREFIX}strip   CACHE FILEPATH "")
set(CMAKE_NM           ${RK_TOOL_DIR}/${RK_PREFIX}nm      CACHE FILEPATH "")
set(CMAKE_OBJCOPY      ${RK_TOOL_DIR}/${RK_PREFIX}objcopy CACHE FILEPATH "")
set(CMAKE_OBJDUMP      ${RK_TOOL_DIR}/${RK_PREFIX}objdump CACHE FILEPATH "")
set(CMAKE_READELF      ${RK_TOOL_DIR}/${RK_PREFIX}readelf CACHE FILEPATH "")

set(CMAKE_SYSROOT ${RK_TOOLCHAIN_ROOT}/aarch64-buildroot-linux-gnu/sysroot)

# 头文件、库、CMake 包只在 sysroot 里找；可执行程序（构建工具）在主机上找。
# 自己编的 FFmpeg（~/rk-toolchain/ffmpeg-rk7）不在 sysroot 里，cmake/FindFFMPEG.cmake 用 NO_CMAKE_FIND_ROOT_PATH 单独找
set(CMAKE_FIND_ROOT_PATH ${CMAKE_SYSROOT})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# pkg-config 也只查 sysroot 里的 .pc
set(ENV{PKG_CONFIG_SYSROOT_DIR} ${CMAKE_SYSROOT})
set(ENV{PKG_CONFIG_LIBDIR} ${CMAKE_SYSROOT}/usr/lib/pkgconfig:${CMAKE_SYSROOT}/usr/share/pkgconfig)
set(ENV{PKG_CONFIG_PATH} "")

# Qt5 的代码生成工具：moc（Q_OBJECT）、uic（.ui → C++）、rcc（.qrc → C++）、qmake。
# sysroot 里 Qt5CoreConfigExtras.cmake 等把它们的路径写死成 /opt/atk-dlrk3588-toolchain/bin/xxx：
#   - Mac 上没有这个路径，而且它们是 x86_64 Linux 程序，要和 gcc 一样走转发脚本；
#   - Linux 主机上工具链不一定装在 /opt 下。
# Qt5 的配置写的是 if (NOT TARGET Qt5::moc) 才创建，这里先把 target 建好、指向 RK_TOOL_DIR，它就不再检查写死的路径。
# 外面套 if (NOT TARGET ...)：工具链文件会被读好几遍，同一个 target 建两次会报错
foreach (qtToolName qmake moc uic rcc)
    if (NOT TARGET Qt5::${qtToolName})
        add_executable(Qt5::${qtToolName} IMPORTED)
        set_target_properties(Qt5::${qtToolName} PROPERTIES
            IMPORTED_LOCATION ${RK_TOOL_DIR}/${qtToolName})
    endif ()
endforeach ()
