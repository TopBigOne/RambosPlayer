cmake_minimum_required(VERSION 3.16)
project(RambosPlayer VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /FS)
endif()

# 三个构建环境：
#   - Windows（preset default）：Qt 5.14.2 + vcpkg FFmpeg（vcpkg 自带 FindFFMPEG）
#   - Mac 原生（preset mac）：Qt 6（Homebrew）+ scripts/macos/build_ffmpeg_mac.sh 编出的 FFmpeg 7.0
#   - RK3588 交叉编译（preset rk3588-mac / rk3588-linux）：Qt 5.15.8（sysroot）+ scripts/rk3588/build_ffmpeg_rk.sh
#     编出的 ffmpeg-rockchip 7.0；cmake/RK3588.cmake 提供 rambos_apply_rk3588()：glibc 2.37 兼容、板子上的 rpath
# Mac 和 RK3588 都用项目自带的 cmake/FindFFMPEG.cmake。
if(CMAKE_CROSSCOMPILING OR APPLE)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Qt 6 优先、没有再用 Qt 5；Qt 5 / Qt 6 的 API 差异集中在 src/common/qtcompat.h。
# target 写成 Qt${QT_VERSION_MAJOR}::Xxx 而不是无版本号的 Qt::Xxx：Windows 的 Qt 5.14 还不支持后者。
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Multimedia Svg Network)
message(STATUS "RambosPlayer：Qt ${QT_VERSION}")

# Homebrew 的 Qt 6 是 framework 形式，include/QtCore/qstring.h 这类只是一层转发壳（#include_next 到
# QtCore.framework/Headers/qstring.h），framework 里的 QString 又写成 #include <QtCore/qstring.h>。
# clang 靠 -F framework 搜索能找到真正的头文件，但 CLion 的代码分析引擎（Nova）既不认 framework 搜索也解析不了
# include_next，会把 QString 等所有 Qt 类型标红。这里做两件事，对编译结果没有影响：
#   1. 各模块 framework 的 Headers 目录排到 include 路径最前面：<QString> 直接命中真正的头文件；
#   2. 在构建目录建 qt-framework-includes/QtXxx -> QtXxx.framework/Headers 软链接并加进 include 路径：
#      <QtCore/qstring.h> 也直接命中真正的头文件，不再落到转发壳上。
# 用法：rambos_qt_framework_headers(target Core Gui ...)
function(rambos_qt_framework_headers target)
    if(NOT APPLE OR NOT QT_VERSION_MAJOR EQUAL 6)
        return()
    endif()
    set(_link_dir "${CMAKE_BINARY_DIR}/qt-framework-includes")
    foreach(_module ${ARGN})
        if(NOT TARGET Qt6::${_module})
            continue()
        endif()
        get_target_property(_location Qt6::${_module} LOCATION)
        if(NOT _location MATCHES "^(.*)/Qt${_module}\\.framework/")
            continue()
        endif()
        set(_fw_lib_dir "${CMAKE_MATCH_1}")
        target_include_directories(${target} SYSTEM BEFORE PRIVATE "${_fw_lib_dir}/Qt${_module}.framework/Headers")
        # 软链接目录覆盖所有 Qt framework（Widgets 的头文件会 include <QtGui/...> 等，不只是本 target 直接用的模块）
        if(NOT EXISTS "${_link_dir}/QtCore")
            file(MAKE_DIRECTORY "${_link_dir}")
            file(GLOB _frameworks LIST_DIRECTORIES true "${_fw_lib_dir}/Qt*.framework")
            foreach(_fw ${_frameworks})
                get_filename_component(_name "${_fw}" NAME_WE)
                if(IS_DIRECTORY "${_fw}/Headers")
                    file(CREATE_LINK "${_fw}/Headers" "${_link_dir}/${_name}" SYMBOLIC)
                endif()
            endforeach()
        endif()
    endforeach()
    if(EXISTS "${_link_dir}/QtCore")
        target_include_directories(${target} SYSTEM BEFORE PRIVATE "${_link_dir}")
    endif()
endfunction()
find_package(FFMPEG REQUIRED)

if(CMAKE_CROSSCOMPILING)
    include(RK3588)
endif()

# 源码按功能模块分目录（说明见 CLAUDE.md「Source Layout」）：
#   app/       程序入口、主窗口（把各模块组装起来）
#   common/    跨模块基础设施：FrameQueue、日志、Qt 5/6 兼容层、时间工具、硬解探测
#   output/    压缩包输出端：MuxThread（RTMP / SRT -c copy 推流）、LocalRecorder（本地录制），player 和 streaming 共用
#   player/    本地播放 / 拉流管线：解复用 → 解码 → 音视频同步 → 渲染
#   filter/    视频滤镜：FilterGraph + 滤镜面板
#   streaming/ 推流：重解码 → 重编码 → MPEG-TS / FLV / RTMP / SRT 输出
#   editor/    剪辑：时间轴、缩略图、浏览剪切 / 多段剪切、导出
#   merge/     合并：视频拼接、音频混音、音视频混流及其面板
#   resources/ qrc 资源：图标、样式表、mpegts.min.js
# 各模块目录都加进 include 路径，源码里仍写 #include "demuxthread.h"，不用带目录前缀。
set(RAMBOS_SRC_MODULES app common output player filter streaming editor merge)
set(RAMBOS_INCLUDE_DIRS)
foreach(_m ${RAMBOS_SRC_MODULES})
    list(APPEND RAMBOS_INCLUDE_DIRS "${CMAKE_SOURCE_DIR}/src/${_m}")
endforeach()

add_executable(RambosPlayer WIN32
    src/resources/resources.qrc
    # app
    src/app/main.cpp
    src/app/mainwindow.cpp
    # common（纯头文件也列进来：CLion 按所属 target 的 include 路径分析它，否则 qtcompat.h 里的 Qt 类会被标红）
    src/common/logger.cpp
    src/common/hwaccel.cpp
    src/common/framequeue.h
    src/common/qtcompat.h
    src/common/timeutil.h
    # player
    src/player/playercontroller.cpp
    src/player/demuxthread.cpp
    src/player/videodecodethread.cpp
    src/player/frameconvertthread.cpp
    src/player/audiodecodethread.cpp
    src/player/videorenderer.cpp
    src/player/avsync.cpp
    # output
    src/output/muxthread.cpp
    src/output/localrecorder.cpp
    # filter
    src/filter/filtergraph.cpp
    src/filter/filterpanel.cpp
    # streaming
    src/streaming/streamcontroller.cpp
    src/streaming/streamconfigdialog.cpp
    src/streaming/streampipeline.cpp
    src/streaming/streamdecoder.cpp
    src/streaming/encodethread.cpp
    src/streaming/audioencodethread.cpp
    src/streaming/mpegtsserver.cpp
    src/streaming/httpflvserver.cpp
    # editor
    src/editor/timeline.cpp
    src/editor/thumbnailextractor.cpp
    src/editor/browseclipper.cpp
    src/editor/segmentclipper.cpp
    src/editor/exportworker.cpp
    # merge
    src/merge/mergeworker.cpp
    src/merge/mergepanel.cpp
    src/merge/concatdemuxer.cpp
    src/merge/concatfilter.cpp
    src/merge/audiomixworker.cpp
    src/merge/audiomixpanel.cpp
    src/merge/audiopreviewwindow.cpp
)

# .ui 和 .cpp 放在同一模块目录，AUTOUIC 默认就能找到；mainwindow.ui 里引用的自定义控件头文件靠下面的 include 路径
target_include_directories(RambosPlayer PRIVATE
    ${FFMPEG_INCLUDE_DIRS}
    ${RAMBOS_INCLUDE_DIRS}
)

target_link_libraries(RambosPlayer PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Multimedia
    Qt${QT_VERSION_MAJOR}::Svg
    Qt${QT_VERSION_MAJOR}::Network
    ${FFMPEG_LIBRARIES}
)

if(WIN32)
    target_link_libraries(RambosPlayer PRIVATE dbghelp)
endif()

rambos_qt_framework_headers(RambosPlayer Core Gui Widgets Multimedia Svg Network)

if(CMAKE_CROSSCOMPILING)
    rambos_apply_rk3588(RambosPlayer)
endif()

if(NOT WIN32)
    # 浏览器播放页要用的 js，程序按 applicationDirPath() 找（MpegTsServer / HttpFlvServer），编完拷到程序旁边；
    # RK3588 上由 scripts/rk3588/run_on_board.sh 一起推到板子（Windows 由 release/package.ps1 打包时复制）
    add_custom_command(TARGET RambosPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/src/resources/mpegts.min.js"
            "${CMAKE_SOURCE_DIR}/release/flv.min.js"
            "$<TARGET_FILE_DIR:RambosPlayer>")
endif()

enable_testing()
add_subdirectory(tests EXCLUDE_FROM_ALL)
