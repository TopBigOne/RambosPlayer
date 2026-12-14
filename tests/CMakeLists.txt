find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test Core Gui)
find_package(FFMPEG REQUIRED)

function(add_qt_test name source)
    add_executable(${name} ${source})
    target_include_directories(${name} PRIVATE
        ${FFMPEG_INCLUDE_DIRS}
        ${RAMBOS_INCLUDE_DIRS}     # src 下各模块目录，见顶层 CMakeLists.txt
    )
    target_link_libraries(${name} PRIVATE
        Qt${QT_VERSION_MAJOR}::Test
        Qt${QT_VERSION_MAJOR}::Core
        ${FFMPEG_LIBRARIES}
    )
    rambos_qt_framework_headers(${name} Core Gui Test)   # Mac：让 IDE 能解析 Homebrew Qt 的头文件（见顶层 CMakeLists.txt）
    # RK3588 交叉编译：glibc 2.37 兼容 + 板子上的 rpath（见 cmake/RK3588.cmake）。
    # 测试程序是 aarch64 的，只能推到板子上运行（Mac 原生编译的测试则直接用 ctest 在本机跑）
    if(CMAKE_CROSSCOMPILING)
        rambos_apply_rk3588(${name})
    endif()
    # 测试里用相对路径 tests/data/xxx.mp4，所以 ctest 要在项目根目录下运行（默认是 build 目录下的 tests/）
    add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endfunction()

# Tests enabled as each task is completed:

# Task 2 - FrameQueue
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_framequeue.cpp")
    add_qt_test(TstFrameQueue tst_framequeue.cpp)
endif()

# Task 3 - AVSync
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_avsync.cpp")
    add_qt_test(TstAVSync tst_avsync.cpp)
    target_sources(TstAVSync PRIVATE ${CMAKE_SOURCE_DIR}/src/player/avsync.cpp)
endif()

# Task 4 - DemuxThread
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_demuxthread.cpp")
    add_qt_test(TstDemuxThread tst_demuxthread.cpp)
    # DemuxThread 加了本地录制后依赖 LocalRecorder
    target_sources(TstDemuxThread PRIVATE
        ${CMAKE_SOURCE_DIR}/src/player/demuxthread.cpp
        ${CMAKE_SOURCE_DIR}/src/output/localrecorder.cpp
    )
endif()

# Task 21 - ThumbnailExtractor
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_thumbnailextractor.cpp")
    add_qt_test(TstThumbnailExtractor tst_thumbnailextractor.cpp)
    target_sources(TstThumbnailExtractor PRIVATE ${CMAKE_SOURCE_DIR}/src/editor/thumbnailextractor.cpp)
    # thumbnailextractor.h 用到 QImage（Qt Gui）
    target_link_libraries(TstThumbnailExtractor PRIVATE Qt${QT_VERSION_MAJOR}::Gui)
endif()

# Task 14 - FilterGraph
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_filtergraph.cpp")
    add_qt_test(TstFilterGraph tst_filtergraph.cpp)
    target_sources(TstFilterGraph PRIVATE ${CMAKE_SOURCE_DIR}/src/filter/filtergraph.cpp)
endif()

# Task 9 - Seek Recording
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_seekrecord.cpp")
    add_qt_test(TstSeekRecord tst_seekrecord.cpp)
    target_sources(TstSeekRecord PRIVATE
        ${CMAKE_SOURCE_DIR}/src/player/demuxthread.cpp
        ${CMAKE_SOURCE_DIR}/src/output/localrecorder.cpp
    )
endif()

# Task 13 - HWAccel
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_hwaccel.cpp")
    add_qt_test(TstHWAccel tst_hwaccel.cpp)
    # DemuxThread 依赖 LocalRecorder（本地录制），VideoDecodeThread 依赖 FilterGraph（滤镜）
    target_sources(TstHWAccel PRIVATE
        ${CMAKE_SOURCE_DIR}/src/player/demuxthread.cpp
        ${CMAKE_SOURCE_DIR}/src/output/localrecorder.cpp
        ${CMAKE_SOURCE_DIR}/src/player/videodecodethread.cpp
        ${CMAKE_SOURCE_DIR}/src/filter/filtergraph.cpp
        ${CMAKE_SOURCE_DIR}/src/common/hwaccel.cpp
    )
endif()

# Phase 12 Task 4 - MergeWorker
# tst_mergeworker.cpp 还引用 audiomixer.h / simplemuxer.h，这两个类已在 7f81fcc / 941a06b 里删除，测试需要重写；
# 在那之前跳过，免得 "--test all" 和整体构建失败（2026-12-14 交叉编译时发现，Windows 上同样编不过）
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mergeworker.cpp" AND NOT EXISTS "${CMAKE_SOURCE_DIR}/src/merge/audiomixer.h")
    message(WARNING "TstMergeWorker 已跳过：tst_mergeworker.cpp 引用的 audiomixer.h / simplemuxer.h 已删除，测试需要重写")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mergeworker.cpp")
    add_qt_test(TstMergeWorker tst_mergeworker.cpp)
    target_sources(TstMergeWorker PRIVATE
        ${CMAKE_SOURCE_DIR}/src/merge/concatdemuxer.cpp
        ${CMAKE_SOURCE_DIR}/src/merge/audiomixpanel.cpp
        ${CMAKE_SOURCE_DIR}/src/merge/audiopreviewwindow.cpp
        ${CMAKE_SOURCE_DIR}/src/merge/concatfilter.cpp
        ${CMAKE_SOURCE_DIR}/src/merge/mergeworker.cpp
    )
    target_link_libraries(TstMergeWorker PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)
endif()
