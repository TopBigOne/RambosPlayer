cmake_minimum_required(VERSION 3.16)
project(RambosPlayer VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /FS)
endif()

# 交叉编译（RK3588，preset rk3588-mac / rk3588-linux）时：
#   - 用项目自带的 cmake/FindFFMPEG.cmake，找 scripts/rk3588/build_ffmpeg_rk.sh 编出的 ffmpeg-rockchip 7.0
#   - cmake/RK3588.cmake 提供 rambos_apply_rk3588()：glibc 2.37 兼容、板子上的 rpath
if(CMAKE_CROSSCOMPILING)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets Multimedia Svg Network)
find_package(FFMPEG REQUIRED)

if(CMAKE_CROSSCOMPILING)
    include(RK3588)
endif()

add_executable(RambosPlayer WIN32
    src/resources.qrc
    src/main.cpp
    src/logger.cpp
    src/avsync.cpp
    src/demuxthread.cpp
    src/hwaccel.cpp
    src/filtergraph.cpp
    src/videodecodethread.cpp
    src/audiodecodethread.cpp
    src/videorenderer.cpp
    src/playercontroller.cpp
    src/mainwindow.cpp
    src/filterpanel.cpp
    src/encodethread.cpp
    src/audioencodethread.cpp
    src/muxthread.cpp
    src/streamcontroller.cpp
    src/streamconfigdialog.cpp
    src/localrecorder.cpp
    src/thumbnailextractor.cpp
    src/browseclipper.cpp
    src/segmentclipper.cpp
    src/timeline.cpp
    src/exportworker.cpp
    src/httpflvserver.cpp
    src/streamdecoder.cpp
    src/streampipeline.cpp
    src/mpegtsserver.cpp
    src/concatdemuxer.cpp
    src/concatfilter.cpp
    src/mergeworker.cpp
    src/mergepanel.cpp
    src/audiomixworker.cpp
    src/audiomixpanel.cpp
    src/audiopreviewwindow.cpp
)


target_include_directories(RambosPlayer PRIVATE
    ${FFMPEG_INCLUDE_DIRS}
    src/
)

target_link_libraries(RambosPlayer PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Multimedia
    Qt5::Svg
    Qt5::Network
    ${FFMPEG_LIBRARIES}
)

if(WIN32)
    target_link_libraries(RambosPlayer PRIVATE dbghelp)
endif()

if(CMAKE_CROSSCOMPILING)
    rambos_apply_rk3588(RambosPlayer)
    # 浏览器播放页要用的 js，程序按 applicationDirPath() 找（MpegTsServer / HttpFlvServer），编完拷到程序旁边，
    # 部署脚本 scripts/rk3588/run_on_board.sh 一起推到板子
    add_custom_command(TARGET RambosPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/src/mpegts.min.js"
            "${CMAKE_SOURCE_DIR}/release/flv.min.js"
            "$<TARGET_FILE_DIR:RambosPlayer>")
endif()

enable_testing()
add_subdirectory(tests EXCLUDE_FROM_ALL)
