find_package(Qt5 REQUIRED COMPONENTS Test Core Gui)
find_package(FFMPEG REQUIRED)

function(add_qt_test name source)
    add_executable(${name} ${source})
    target_include_directories(${name} PRIVATE
        ${FFMPEG_INCLUDE_DIRS}
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(${name} PRIVATE
        Qt5::Test
        Qt5::Core
        ${FFMPEG_LIBRARIES}
    )
    # RK3588 交叉编译：glibc 2.37 兼容 + 板子上的 rpath（见 cmake/RK3588.cmake）。
    # 测试程序是 aarch64 的，只能推到板子上运行（ctest 在 Mac / x86 主机上跑不了）
    if(CMAKE_CROSSCOMPILING)
        rambos_apply_rk3588(${name})
    endif()
    add_test(NAME ${name} COMMAND ${name})
endfunction()

# Tests enabled as each task is completed:

# Task 2 - FrameQueue
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_framequeue.cpp")
    add_qt_test(TstFrameQueue tst_framequeue.cpp)
endif()

# Task 3 - AVSync
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_avsync.cpp")
    add_qt_test(TstAVSync tst_avsync.cpp)
    target_sources(TstAVSync PRIVATE ${CMAKE_SOURCE_DIR}/src/avsync.cpp)
endif()

# Task 4 - DemuxThread
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_demuxthread.cpp")
    add_qt_test(TstDemuxThread tst_demuxthread.cpp)
    # DemuxThread 加了本地录制后依赖 LocalRecorder
    target_sources(TstDemuxThread PRIVATE
        ${CMAKE_SOURCE_DIR}/src/demuxthread.cpp
        ${CMAKE_SOURCE_DIR}/src/localrecorder.cpp
    )
endif()

# Task 21 - ThumbnailExtractor
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_thumbnailextractor.cpp")
    add_qt_test(TstThumbnailExtractor tst_thumbnailextractor.cpp)
    target_sources(TstThumbnailExtractor PRIVATE ${CMAKE_SOURCE_DIR}/src/thumbnailextractor.cpp)
    # thumbnailextractor.h 用到 QImage（Qt5::Gui）
    target_link_libraries(TstThumbnailExtractor PRIVATE Qt5::Gui)
endif()

# Task 14 - FilterGraph
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_filtergraph.cpp")
    add_qt_test(TstFilterGraph tst_filtergraph.cpp)
    target_sources(TstFilterGraph PRIVATE ${CMAKE_SOURCE_DIR}/src/filtergraph.cpp)
endif()

# Task 9 - Seek Recording
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_seekrecord.cpp")
    add_qt_test(TstSeekRecord tst_seekrecord.cpp)
    target_sources(TstSeekRecord PRIVATE
        ${CMAKE_SOURCE_DIR}/src/demuxthread.cpp
        ${CMAKE_SOURCE_DIR}/src/localrecorder.cpp
    )
endif()

# Task 13 - HWAccel
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_hwaccel.cpp")
    add_qt_test(TstHWAccel tst_hwaccel.cpp)
    # DemuxThread 依赖 LocalRecorder（本地录制），VideoDecodeThread 依赖 FilterGraph（滤镜）
    target_sources(TstHWAccel PRIVATE
        ${CMAKE_SOURCE_DIR}/src/demuxthread.cpp
        ${CMAKE_SOURCE_DIR}/src/localrecorder.cpp
        ${CMAKE_SOURCE_DIR}/src/videodecodethread.cpp
        ${CMAKE_SOURCE_DIR}/src/filtergraph.cpp
        ${CMAKE_SOURCE_DIR}/src/hwaccel.cpp
    )
endif()

# Phase 12 Task 4 - MergeWorker
# tst_mergeworker.cpp 还引用 audiomixer.h / simplemuxer.h，这两个类已在 7f81fcc / 941a06b 里删除，测试需要重写；
# 在那之前跳过，免得 "--test all" 和整体构建失败（2026-12-14 交叉编译时发现，Windows 上同样编不过）
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mergeworker.cpp" AND NOT EXISTS "${CMAKE_SOURCE_DIR}/src/audiomixer.h")
    message(WARNING "TstMergeWorker 已跳过：tst_mergeworker.cpp 引用的 audiomixer.h / simplemuxer.h 已删除，测试需要重写")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_mergeworker.cpp")
    add_qt_test(TstMergeWorker tst_mergeworker.cpp)
    target_sources(TstMergeWorker PRIVATE
        ${CMAKE_SOURCE_DIR}/src/concatdemuxer.cpp
        ${CMAKE_SOURCE_DIR}/src/audiomixpanel.cpp
        ${CMAKE_SOURCE_DIR}/src/audiopreviewwindow.cpp
        ${CMAKE_SOURCE_DIR}/src/concatfilter.cpp
        ${CMAKE_SOURCE_DIR}/src/mergeworker.cpp
    )
    target_link_libraries(TstMergeWorker PRIVATE Qt5::Widgets)
endif()
