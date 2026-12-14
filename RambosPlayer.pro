QT += core gui widgets multimedia svg

CONFIG += c++17
TARGET = RambosPlayer
TEMPLATE = app

# GUI 子系统，不弹控制台窗口
CONFIG += windows

# 禁用 Qt 废弃 API 警告
DEFINES += QT_DEPRECATED_WARNINGS

# UTF-8 源文件（MSVC）
msvc: QMAKE_CXXFLAGS += /utf-8

# ---- FFmpeg（vcpkg）----
# vcpkg 安装路径（与 CMakeLists.txt 的 toolchain 路径一致，按实际修改）
# vcpkg debug/release 库路径分离
FFMPEG_DIR = E:/vcpkg/installed/x64-windows

INCLUDEPATH += $$FFMPEG_DIR/include

FFMPEG_LIBS = -lavcodec -lavformat -lavutil -lavfilter -lavdevice -lswresample -lswscale

CONFIG(debug, debug|release) {
    LIBS += -L$$FFMPEG_DIR/debug/lib $$FFMPEG_LIBS
} else {
    LIBS += -L$$FFMPEG_DIR/lib $$FFMPEG_LIBS
}

# Windows 系统库
win32: LIBS += -ldbghelp -luser32

# ---- 输出目录（统一放在项目目录下，不用 Qt Creator 的 shadow build 目录）----
CONFIG(debug, debug|release) {
    DESTDIR = $$PWD/bin/debug
} else {
    DESTDIR = $$PWD/bin/release
}
# 确保输出目录存在（目录不存在时链接器报错）
QMAKE_PRE_LINK = cmd /c if not exist \"$$shell_path($$DESTDIR)\" mkdir \"$$shell_path($$DESTDIR)\"

# 源码按功能模块分目录（见 CMakeLists.txt 的说明），各模块目录都加进 include 路径，#include 不带目录前缀
INCLUDEPATH += src/app src/common src/output src/player src/filter src/streaming src/editor src/merge

SOURCES += \
    src/app/main.cpp \
    src/common/logger.cpp \
    src/player/avsync.cpp \
    src/player/demuxthread.cpp \
    src/common/hwaccel.cpp \
    src/filter/filtergraph.cpp \
    src/player/videodecodethread.cpp \
    src/player/frameconvertthread.cpp \
    src/player/audiodecodethread.cpp \
    src/player/videorenderer.cpp \
    src/player/playercontroller.cpp \
    src/app/mainwindow.cpp \
    src/filter/filterpanel.cpp \
    src/streaming/encodethread.cpp \
    src/streaming/audioencodethread.cpp \
    src/output/muxthread.cpp \
    src/streaming/streamcontroller.cpp \
    src/streaming/streamconfigdialog.cpp \
    src/output/localrecorder.cpp \
    src/editor/thumbnailextractor.cpp \
    src/editor/browseclipper.cpp \
    src/editor/segmentclipper.cpp \
    src/editor/timeline.cpp \
    src/editor/exportworker.cpp \
    src/streaming/httpflvserver.cpp \
    src/streaming/streamdecoder.cpp \
    src/streaming/streampipeline.cpp \
    src/streaming/mpegtsserver.cpp \
    src/merge/concatdemuxer.cpp \
    src/merge/concatfilter.cpp \
    src/merge/mergeworker.cpp \
    src/merge/mergepanel.cpp \
    src/merge/audiomixworker.cpp \
    src/merge/audiomixpanel.cpp \
    src/merge/audiopreviewwindow.cpp

HEADERS += \
    src/common/framequeue.h \
    src/common/qtcompat.h \
    src/common/timeutil.h \
    src/player/avsync.h \
    src/common/logger.h \
    src/common/hwaccel.h \
    src/filter/filtergraph.h \
    src/player/demuxthread.h \
    src/player/videodecodethread.h \
    src/player/frameconvertthread.h \
    src/player/audiodecodethread.h \
    src/player/videorenderer.h \
    src/player/playercontroller.h \
    src/app/mainwindow.h \
    src/filter/filterpanel.h \
    src/streaming/encodethread.h \
    src/streaming/audioencodethread.h \
    src/output/muxthread.h \
    src/streaming/streamcontroller.h \
    src/streaming/streamconfigdialog.h \
    src/output/localrecorder.h \
    src/editor/thumbnailextractor.h \
    src/editor/browseclipper.h \
    src/editor/segmentclipper.h \
    src/editor/timeline.h \
    src/editor/exportworker.h \
    src/streaming/httpflvserver.h \
    src/streaming/streamdecoder.h \
    src/streaming/streampipeline.h \
    src/streaming/mpegtsserver.h \
    src/merge/concatdemuxer.h \
    src/merge/concatfilter.h \
    src/merge/mergeworker.h \
    src/merge/mergepanel.h \
    src/merge/audiomixworker.h \
    src/merge/audiomixpanel.h \
    src/merge/audiopreviewwindow.h

FORMS += \
    src/app/mainwindow.ui \
    src/filter/filterpanel.ui \
    src/merge/audiomixpanel.ui \
    src/merge/mergepanel.ui

RESOURCES += \
    src/resources/resources.qrc

# 构建后自动将 FFmpeg DLL 复制到 exe 目录（DESTDIR 固定，xcopy 可靠触发）
win32 {
    CONFIG(debug, debug|release) {
        FFMPEG_BIN = $$shell_path($$FFMPEG_DIR/debug/bin)
    } else {
        FFMPEG_BIN = $$shell_path($$FFMPEG_DIR/bin)
    }
    QMAKE_POST_LINK += xcopy /y /q \"$$FFMPEG_BIN\\*.dll\" \"$$shell_path($$DESTDIR)\\\" 1>nul
}
