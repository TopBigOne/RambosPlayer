# 交叉编译（RK3588）时查找 FFmpeg 的模块。只在 CMAKE_CROSSCOMPILING 时由 CMakeLists.txt 加进 CMAKE_MODULE_PATH；
# Windows 上走 vcpkg 自带的 FindFFMPEG，不用这个文件。
#
# 找的是 scripts/rk3588/build_ffmpeg_rk.sh 编出来的 ffmpeg-rockchip 7.0（带 rkmpp 硬编解码、rkrga、x264、OpenSSL 3），
# 默认在 ~/rk-toolchain/ffmpeg-rk7，可用 -DFFMPEG_PREFIX=... 覆盖。
#
# 为什么不用 sysroot 里的 FFmpeg：sysroot 是 4.4（libavcodec 58），代码用了 5.1 才有的 AVChannelLayout，
# 而且没有 rkmpp，也没有任何 H.264 编码器。
#
# 为什么不走 pkg-config：工具链的 pkg-config 会给所有路径加 sysroot 前缀，FFMPEG_PREFIX 不在 sysroot 里。
# NO_CMAKE_FIND_ROOT_PATH：工具链文件把 find_* 限制在 sysroot 里（CMAKE_FIND_ROOT_PATH_MODE_* ONLY），
#   会把路径改写成 sysroot/路径；FFMPEG_PREFIX 在 sysroot 外面，要关掉这个改写。
#
# 产出：FFMPEG_INCLUDE_DIRS、FFMPEG_LIBRARIES、FFMPEG_LIBRARY_DIR

set(FFMPEG_PREFIX "$ENV{HOME}/rk-toolchain/ffmpeg-rk7" CACHE PATH "交叉编译好的 FFmpeg 安装目录（含 include/ 和 lib/）")

set(_ffmpeg_components
    avformat
    avcodec
    avutil
    avfilter
    avdevice
    swscale
    swresample
)

find_path(FFMPEG_INCLUDE_DIR
    NAMES libavcodec/avcodec.h
    PATHS "${FFMPEG_PREFIX}/include"
    NO_DEFAULT_PATH
    NO_CMAKE_FIND_ROOT_PATH
)

set(FFMPEG_LIBRARIES "")
set(_ffmpeg_missing "")
foreach(_comp ${_ffmpeg_components})
    find_library(FFMPEG_${_comp}_LIBRARY
        NAMES ${_comp}
        PATHS "${FFMPEG_PREFIX}/lib"
        NO_DEFAULT_PATH
        NO_CMAKE_FIND_ROOT_PATH
    )
    mark_as_advanced(FFMPEG_${_comp}_LIBRARY)
    if(FFMPEG_${_comp}_LIBRARY)
        list(APPEND FFMPEG_LIBRARIES ${FFMPEG_${_comp}_LIBRARY})
    else()
        list(APPEND _ffmpeg_missing ${_comp})
    endif()
endforeach()

set(FFMPEG_INCLUDE_DIRS ${FFMPEG_INCLUDE_DIR})
set(FFMPEG_LIBRARY_DIR "${FFMPEG_PREFIX}/lib")

if(_ffmpeg_missing)
    message(STATUS "FFmpeg：${FFMPEG_PREFIX}/lib 下缺少 ${_ffmpeg_missing}，先运行 scripts/rk3588/build_ffmpeg_rk.sh")
    # 缺任何一个组件都算没找到（清空后 find_package_handle_standard_args 会报错），免得链接阶段才报一堆 undefined reference
    set(FFMPEG_LIBRARIES "")
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(FFMPEG
    REQUIRED_VARS FFMPEG_INCLUDE_DIR FFMPEG_LIBRARIES
)

mark_as_advanced(FFMPEG_INCLUDE_DIR)
