# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

RambosPlayer is a multithreaded multimedia player + HTTP-MPEG-TS low-latency streamer built with C++17, Qt 5 / Qt 6 (macOS: Qt 6 from Homebrew; RK3588 board: 5.15.8; Windows: 5.14.2), and FFmpeg 7.x (code requires ≥ 5.1 for `AVChannelLayout`; macOS: FFmpeg 7.0 built from source with VideoToolbox; RK3588: ffmpeg-rockchip 7.0 with rkmpp; Windows: vcpkg). Day-to-day development happens on macOS (native build), and the same code is cross-compiled for the ATK-DLRK3588 board (Linux 5.10 Buildroot); the original Windows build is kept working. The goal is to learn audio/video sync, hardware decoding, and real-time streaming. The project implements a **dual pipeline**: local playback and HTTP-MPEG-TS push streaming (via StreamPipeline + MpegTsServer to browser mpegts.js).

- Master plan: `docs/plan/DEVPLAN.md`
- Detailed TDD execution plan (Phase 1–6): `docs/superpowers/plans/2026-04-26-rambos-player-core.md`
- Low-latency streaming design: `docs/design/low-latency-streaming.md`
- Docs index (分类目录说明): `docs/readme.md`

## Rules

- **Qt UI 控件布局**：所有界面控件必须在 `.ui` 文件中用 Qt Designer 绘制，不在 `.cpp` 中用代码动态创建控件，保持布局可视化可调整。`.cpp` 只负责信号连接和逻辑，不做布局。
- **头文件类注释**：每个类定义前必须有简短的中文注释，说明该类的职责、驱动方式和关键行为（3–5 行）。
- **头文件私有成员注释**：`private:` 区块中每个成员变量必须有行尾注释，说明其用途。
- **源文件函数注释**：每个函数定义前必须有一行或多行中文注释，说明该函数的职责与关键行为（非显而易见的逻辑需说明原因）。
- **新增源文件同步 .pro**：每次新增 `.cpp`、`.h` 或 `.ui` 文件时，必须同步更新 `RambosPlayer.pro` 的 `SOURCES`、`HEADERS` 或 `FORMS` 对应列表，保持 qmake 构建与 CMake 一致。（`.pro` 只用于 Windows qmake，Mac 和 RK3588 只走 CMake，但两边的文件列表仍要一致。）
- **Qt 5 / Qt 6 兼容**：Mac 用 Qt 6，板子 Qt 5.15、Windows Qt 5.14。Qt 5/6 有差异的 API（QtMultimedia 的音频输出 / 录音 / 设备、`QMediaPlayer`、`QTextStream::setCodec`、`QMouseEvent::globalPos` 等）一律经 `src/common/qtcompat.h` 的别名和函数调用，业务代码里不直接写 `#if QT_VERSION`；CMake 里写 `Qt${QT_VERSION_MAJOR}::Xxx`（Qt 5.14 不支持无版本号的 `Qt::Xxx`）。注意 Qt 6 的 `QAudioOutput` 和 Qt 5 的是两个不同的类，Qt 6 的 `QMediaPlayer` 必须先 `qtcompat::setupPlayer()` 否则没声音。
- **平台相关代码**：Windows 专用代码用 `#ifdef Q_OS_WIN` / `_WIN32` 隔离，RK3588（Linux）专用代码用 `#ifndef _WIN32` 或 `Q_OS_LINUX`，macOS 专用用 `Q_OS_MACOS`；改动后 Mac 和 RK3588 都要编译通过（`cmake --build --preset mac` + `cmake --build --preset rk3588-mac`）。RK3588 上没有 D3D11VA / nvenc，硬解用 `h264_rkmpp` / `hevc_rkmpp`（输出 `AV_PIX_FMT_DRM_PRIME`），硬编用 `h264_rkmpp`。
- **Bug 修复记录**：开发计划之外发现并修复的问题，修复完成后必须追加到 `docs/plan/BUGFIX-LOG.md`，按已有模板填写日期、现象、根因、修复方案和涉及文件。
- **崩溃排查**：程序崩溃时，**第一步必须读取日志文件**（`<exe>/logs/rambos_*.log`）定位崩溃前最后一条消息；根据日志内容缩小范围后再改代码，不得在未读日志的情况下盲目猜测原因。
  - macOS：日志在项目根 `logs/`（从项目根运行 `build-mac/RambosPlayer` 时）；崩溃时 Logger 的信号处理器会在日志末尾写 `*** CRASH: SIGSEGV ***` 和带函数名的调用栈。
  - RK3588：日志在板子 `/userdata/rambos/logs/`，用 `adb shell "tail -n 100 /userdata/rambos/logs/rambos_*.log"` 或 `adb pull` 读取；崩溃时日志末尾有 `*** CRASH: ... ***` 和调用栈，主程序的帧形如 `RambosPlayer(+0x2cdf0)`，用 `~/rk-toolchain/mac-bin/aarch64-buildroot-linux-gnu-addr2line -Cfe build-rk3588/RambosPlayer 0x2cdf0` 还原到源码行。退出码 139 = 段错误、134 = abort、143 = 被 kill。
  - Windows：若同目录存在 `crash_*.dmp`，提示用户用 WinDbg / Visual Studio 加载并附上 `.pdb` 查看调用栈。
- **画 HTML/SVG 图表**：生成 SVG 时必须遵守以下规则，否则会反复报错：
  1. **不用 bash heredoc 传 Python 代码**：heredoc 遇到 SVG 特殊字符会直接报错，必须先用 Write 工具将 Python 脚本写入文件，再用 `python xxx.py` 执行。
  2. **SVG 文本节点必须转义**：`&` → `&amp;`，`<` → `&lt;`，`>` → `&gt;`，重点检查代码片段（如 `avio_closep(&pb)`）和泛型类型名（如 `FrameQueue<T>`）。
  3. **生成后必须验证 XML**：执行 `python -c "import xml.etree.ElementTree as ET; ET.parse('file.svg')"` 确认合法，有错误必须修复后再写入 HTML。
  4. **临时脚本用完即删**：生成结束后删除 `gen_diagram.py` 等中间文件，不留在 `docs/` 目录。

- **Git commit 信息必须用中文描述**
- **commit 时机与内容**：代码由用户自行测试验收后手动触发 commit，Claude 不主动提交。每个模块只提交一次，Claude 的职责是在用户说"提交"之前准备好所有内容：
  1. 代码 + 测试实现完成（用户自行运行测试验收）
  2. 更新进度文档：`readme.md`、`docs/plan/DEVPLAN.md`、`docs/superpowers/README.md`
  3. 更新面试文档：`docs/interview/interview-claude-code-workflow.md`（补充该模块的设计决策、TDD 案例、Q&A）
  4. 用户确认后说"提交"，Claude 执行**一次性统一 commit**，不拆分

### 推流 Seek 规则

推流模式的 seek 使用 **nullptr sentinel** 机制传播到所有下游线程：
1. DemuxThread seek → 向所有 packet 队列 push nullptr
2. StreamDecoder 收到 nullptr → `avcodec_flush_buffers` + 向输出队列 push nullptr
3. EncodeThread 收到 nullptr → `reopenCodec()` 重建 libx264 编码器
4. AudioEncodeThread 收到 nullptr → drain FIFO + `reopenCodec()` 重建 AAC 编码器
5. MpegTsServer 收到 nullptr → PTS remap 续接基点，**不 disconnect 客户端**

**AAC 编码器 seek 关键点**：`avcodec_flush_buffers` 无法清除内部 ~2048 samples lookahead 缓冲，旧缓存帧的 PTS 会污染 `audioSegBase_` 导致 remap 后 PTS 为负数 → `audio write error: Invalid argument`。必须销毁重建编码器上下文（`reopenCodec()`）。

**浏览器卡死排查**：如果推流 seek 后平板浏览器卡住，第一步检查日志中是否有 `disconnecting ... client(s) due to seek`。seek 后不应断开客户端，PTS remap 足以保持流连续性。其次检查日志中 `audio write error` 或 `video write error`，确认编码器是否正确重建。

## Environment

### macOS（日常开发，原生编译运行）

| Item | Value |
|------|-------|
| IDE | VSCode + CMake Tools 扩展（调试用 `.vscode/launch.json` 的 macOS 配置，lldb） |
| UI | Qt 6（Homebrew：`brew install qt`，`/opt/homebrew/opt/qt`）。`/Applications/Qt Creator.app` 里的 Qt 只是 IDE 自带运行库，不能用来编译 |
| FFmpeg | 7.0.2，`scripts/macos/build_ffmpeg_mac.sh` 用 `third_lib/ffmpeg-rockchip` 的 7.0 分支编到 `~/mac-deps/ffmpeg7`（VideoToolbox + x264 + OpenSSL 3 + SRT；x264 / openssl@3 / srt 用 Homebrew 的） |
| Build system | CMake preset `mac`（Unix Makefiles，输出 `build-mac/`）；`~/.zshrc` 里的 `LDFLAGS` / `CPPFLAGS` 由 preset 清空 |
| CLion | 启用 CMake Profile「macOS native (Qt 6 + FFmpeg 7.0)」，Toolchain 用 System（Bundled LLDB），运行配置 Working directory 填 `$ProjectFileDir$`。Homebrew Qt 的 `include/QtXxx/*.h` 是 `#include_next` 转发壳，CLion Nova 解析不了会把所有 Qt 类型标红；顶层 `CMakeLists.txt` 的 `rambos_qt_framework_headers()` 把 framework 的 Headers 目录排到最前面，并在 `build-mac/qt-framework-includes/` 建 `QtXxx -> QtXxx.framework/Headers` 软链接（让 `<QtCore/qmutex.h>` 也命中真头文件）来绕开它，别删 |

### Windows（原桌面开发环境，保持可编译）

| Item | Value |
|------|-------|
| IDE | VSCode + CMake Tools 扩展 |
| UI | Qt 5.14.2（`E:\Qt\Qt5.14.2\5.14.2\msvc2017_64`） |
| FFmpeg | vcpkg，toolchain `D:\vcpkg\scripts\buildsystems\vcpkg.cmake` |
| Build system | CMake 3.16+，preset `default`，生成器 Visual Studio 15 2017 x64 |

### RK3588（正点原子 ATK-DLRK3588 板子，交叉编译）

| Item | Value |
|------|-------|
| 目标板 | ATK-DLRK3588，Linux 5.10 Buildroot，glibc 2.37，Qt 5.15.8（Wayland/weston），DSI 竖屏 1080×1920 |
| 编译主机 | Mac（M 系列）+ OrbStack 的 `rk-dev`（x86_64 Ubuntu）；或家里 x86_64 Linux 主机 |
| 工具链 | 正点原子 gcc 10.4：Mac `~/rk-toolchain/atk-dlrk3588-toolchain`（编译器 / moc 等经 `~/rk-toolchain/mac-bin/` 转发到 rk-dev），Linux `/opt/atk-dlrk3588-toolchain` |
| CMake 工具链文件 | `cmake/rk3588-toolchain.cmake`（preset `rk3588-mac` / `rk3588-linux`，输出 `build-rk3588/`） |
| FFmpeg | ffmpeg-rockchip **7.0**（rkmpp 硬编解码 + rkrga + x264 + OpenSSL 3），`scripts/rk3588/build_ffmpeg_rk.sh` 编到 `~/rk-toolchain/ffmpeg-rk7`；源码在 `~/Documents/AV/third_lib/`（ffmpeg-rockchip、openssl、x264） |
| 板子上的目录 | 程序 `/userdata/rambos/`，FFmpeg 库 `/userdata/ffmpeg-rk/lib`，新版 MPP `/userdata/mpp_build/lib`（rpath 已写进程序） |
| 连接方式 | adb（OTG 口 USB 线），不需要板子 IP；同时插着手机时用 `ADB_SERIAL=板子序列号` |

**RK3588 交叉编译的坑（已在脚本 / CMake 里处理，改动相关文件时别弄丢）：**
- 板子 glibc 2.37、sysroot 2.38：`scripts/rk3588/glibc237_compat.h`（fmod 绑回 GLIBC_2.17）+ `glibc237_isoc23_shim.c`（补 `__isoc23_strtol` 等）。编完必须确认没有 `GLIBC_2.38` 符号。
- sysroot 里自带 FFmpeg 4.4、x264 161、OpenSSL 1.1.1，链接时会抢在自己编的版本前面 → 自己的 `-L` 必须排第一。
- 工具链 `bin/` 里有一堆 Buildroot 主机工具（perl 等），只能追加在 PATH 末尾。
- Mac 的 `~/.zshrc` 设了 `LDFLAGS`（Mac 版 Qt6），工具链文件里已清掉主机的 `CFLAGS/LDFLAGS` 等环境变量。
- `/opt/homebrew` 在 rk-dev 里只能经 `/mnt/mac/opt/homebrew` 访问，`mac-bin/rk-tool-wrapper` 会转换参数里的这个路径。
- moc / uic / rcc 在 rk-dev 里往 Mac 目录写输出时偶尔报 `moc: Cannot create ...`（OrbStack 文件共享的竞争），`mac-bin/rk-tool-wrapper` 遇到这个报错会自动重试 3 次。

## Build & Test Commands

### macOS（原生）

```bash
# 第一次：brew install qt x264 openssl@3 srt nasm pkg-config，然后编 FFmpeg 7.0（约 5～10 分钟，编好就跳过；CLEAN=1 重编）
scripts/macos/build_ffmpeg_mac.sh

# Configure + Build
cmake --preset mac
cmake --build --preset mac

# 运行（在项目根运行，日志写到 ./logs/）
build-mac/RambosPlayer

# 单元测试（测试是 EXCLUDE_FROM_ALL，要先编；ctest 的工作目录已设为项目根）
cmake --build build-mac --target TstFrameQueue TstAVSync TstDemuxThread TstThumbnailExtractor TstFilterGraph TstSeekRecord TstHWAccel
QT_QPA_PLATFORM=offscreen ctest --preset mac
```

### Windows

```powershell
# Configure（首次或 CMakeLists.txt 修改后）
cmake --preset default

# Build Debug
cmake --build build --config Debug

# Build Release
cmake --build build --config Release

# Run tests
ctest --test-dir build --config Debug --output-on-failure
```

To run a single test:
```powershell
.\build\Debug\TstFrameQueue.exe
.\build\Debug\TstAVSync.exe
.\build\Debug\TstDemuxThread.exe
```

### RK3588（Mac 或 Linux 主机上执行）

```bash
# 第一次（或改了 FFmpeg / OpenSSL / x264 版本）：交叉编译 FFmpeg，Mac 上约 30 分钟，已编好的部分会跳过；CLEAN=1 全部重编
scripts/rk3588/build_ffmpeg_rk.sh

# Configure + Build（Mac 用 rk3588-mac，Linux 主机用 rk3588-linux）
cmake --preset rk3588-mac
cmake --build --preset rk3588-mac

# 编译 → adb 推到板子（含 FFmpeg 库，没变就跳过）→ 在板子屏幕上运行
scripts/rk3588/run_on_board.sh [程序参数]
scripts/rk3588/run_on_board.sh --deploy-only      # 只推送不运行

# 单元测试：测试程序是 aarch64 的，只能在板子上跑（ctest 在本机跑不了）
scripts/rk3588/run_on_board.sh --test TstFrameQueue
scripts/rk3588/run_on_board.sh --test all

# 板子没连时：不碰硬件的测试可以在 rk-dev 里用 qemu-aarch64 跑（rkmpp / 显示 / 声音相关的只能上板）
# 注意 rk-dev 里 $HOME 是 /home/dev，不是 /Users/dev，路径要写全
orb -m rk-dev qemu-aarch64-static -L /Users/dev/rk-toolchain/atk-dlrk3588-toolchain/aarch64-buildroot-linux-gnu/sysroot \
    -E LD_LIBRARY_PATH=/Users/dev/rk-toolchain/ffmpeg-rk7/lib -E QT_QPA_PLATFORM=offscreen build-rk3588/tests/TstFrameQueue
```

## Packaging（Windows）

打包脚本位于 `release/package.ps1`，在 Release 编译完成后运行（只适用于 Windows；RK3588 用 `scripts/rk3588/run_on_board.sh --deploy-only` 部署）：

```powershell
cd release
.\package.ps1                    # 默认版本 1.0.0
.\package.ps1 -Version "1.2.0"  # 指定版本号
```

脚本执行流程：
1. 从 `build/Release/RambosPlayer.exe` 复制 exe 到 `release/dist/`
2. `windeployqt` 收集 Qt 运行时 DLL
3. 从 vcpkg 复制 FFmpeg DLL（avcodec / avformat / avutil / avfilter / swresample / swscale）
4. 从 `build/Release/` 复制额外 DLL（libx264、srt、libcrypto 等）
5. 复制 `mpegts.min.js`（优先从 `build/Release/` 找，次选 `build/Debug/`，或从 CDN 下载）
6. 打包为 `release/RambosPlayer-vX.X.X.zip`

输出：
- `release/dist/` — 展开目录，可直接运行验证
- `release/RambosPlayer-vX.X.X.zip` — 最终分发包

## Architecture

The project has two pipelines sharing the same demux/decoder infrastructure:

### Local Playback Pipeline (player mode)

```
DemuxThread
  ├─ videoPacketQueue (FrameQueue<AVPacket*>, cap 100)
  └─ audioPacketQueue (FrameQueue<AVPacket*>, cap 400)
        │
        ▼
VideoDecodeThread          AudioDecodeThread
  └─ videoFrameQueue         ├─ QAudioOutput (PCM out)
       (cap 15)              └─ updates AVSync::audioClock()
        │                          │
        └──────── VideoRenderer ◄──┘
                  (QTimer 1ms, QPainter, AVSync-gated)
        │
        └─ PlayerController (owns all components, exposes open/play/pause/stop/seek/setVolume)
        │
        └─ MainWindow (QSlider progress, volume, double-click fullscreen)
```

### HTTP-MPEG-TS Streaming Pipeline (推流模式, StreamPipeline)

```
DemuxThread → StreamDecoder (redecode to raw frames)
  ├─ restreamVideoQ (FrameQueue<AVFrame*>, cap 30)
  └─ restreamAudioQ (FrameQueue<AVFrame*>, cap 200)
        │              │
        ▼              ▼
  EncodeThread     AudioEncodeThread
  (libx264/h264)   (AAC, swr+audio_fifo buffer)
        │              │
        ▼              ▼
  MpegTsServer  (AVFormatContext, MPEG-TS muxer, custom AVIO writeCallback)
        │
        ├─ broadcastData() → streamClients_ (QTcpSocket* live push)
        ├─ headerBytes_ + segmentBytes_ → pendingClients_ (late-join catch-up)
        └─ HTTP server (QTcpServer) → browser mpegts.js via chunked HTTP
```

### Seek Flow (sentinel-based)

```
DemuxThread::seek()
  → sends nullptr sentinel into videoPacketQueue & audioPacketQueue
  → StreamDecoder: avcodec_flush_buffers + nullptr sentinel to output queues
  → EncodeThread / AudioEncodeThread: reopenCodec() to rebuild encoder
    (libx264 flush_buffers → EOS; AAC lookahead ~2048 samples can't flush)
  → MpegTsServer: PTS remap (videoAccumPts_, audioAccumPts_) maintains continuity
```

**Key design rules:**
- Audio clock (`AVSync`) is the master clock for local playback.
- `FrameQueue<T>` is the only cross-thread communication mechanism — no direct Qt signal/slot between decode/encode threads.
- `PlayerController` owns all player components; `StreamPipeline` owns all streaming components.
- **AAC encoder** internal lookahead (~2048 samples) cannot be cleared by `avcodec_flush_buffers` — must rebuild context via `reopenCodec()` on seek.
- **libx264 encoder** `avcodec_flush_buffers` enters EOS state — must rebuild context via `reopenCodec()` on seek.
- MpegTsServer uses PTS remapping (`pkt->pts - segBase_ + accumPts_`) for stream continuity across seek.
- New clients (late-join) receive `headerBytes_` (PAT/PMT) + `segmentBytes_` (current GOP TS data).

## Source Layout

```
src/                        # 按功能模块分目录；各模块目录都在 include 路径里，#include 不带目录前缀
  app/                      # 程序入口与组装
    main.cpp                #   QApplication、Logger、样式表
    mainwindow.h/.cpp/.ui   #   主窗口：把 player / streaming / editor / merge / filter 接到 UI 上
  common/                   # 跨模块基础设施，不依赖任何业务模块
    framequeue.h            #   header-only 有界阻塞队列（线程间唯一通信方式）
    logger.h/.cpp           #   日志 + 崩溃处理（Windows minidump / POSIX 信号调用栈）
    qtcompat.h              #   Qt 5 / Qt 6 API 差异封装
    timeutil.h              #   时间格式化
    hwaccel.h/.cpp          #   硬解能力探测（D3D11VA / rkmpp）
  output/                   # 压缩包输出端，只依赖 common；player 和 streaming 共用
    muxthread               #   RTMP / SRT 输出（-c copy，seek 后 PTS 续接）
    localrecorder           #   播放 / 拉流中录制（-c copy，seek 后 PTS 连续）
  player/                   # 本地播放 / 拉流管线（PlayerController 持有全部组件）
    playercontroller        #   open/play/pause/stop/seek/setVolume，异步探测
    demuxthread             #   av_read_frame 循环、按流分发、网络流重连
    videodecodethread       #   视频解码（硬解失败回退软解）+ FilterGraph
    audiodecodethread       #   swr_convert → S16 stereo 44100 → 音频输出，更新音频时钟
    videorenderer           #   QWidget，sws_scale → RGB32，AVSync 控制出帧
    avsync                  #   原子音频时钟、videoDelay()
  filter/                   # 视频滤镜：filtergraph（libavfilter 封装）+ filterpanel(.ui)
  streaming/                # 推流（StreamController / StreamPipeline 持有全部组件）
    streamcontroller        #   多路输出生命周期；streamconfigdialog 推流配置对话框
    streampipeline          #   StreamDecoder + 编码线程 + MpegTsServer 的生命周期
    streamdecoder           #   重解码为原始帧
    encodethread            #   libx264 / 硬编（seek 时 reopenCodec）
    audioencodethread       #   AAC（swr + audio_fifo，seek 时 reopenCodec）
    mpegtsserver            #   HTTP-MPEG-TS 服务器（muxer + 广播 + late-join）
    httpflvserver           #   HTTP-FLV 服务器
  editor/                   # 剪辑：timeline、thumbnailextractor、browseclipper、segmentclipper、exportworker
  merge/                    # 合并：mergeworker / concatdemuxer / concatfilter（拼接）、audiomixworker（混音）及面板
  resources/                # resources.qrc、style.qss、icons/、mpegts.min.js
tests/
  tst_framequeue.cpp
  tst_avsync.cpp
  tst_demuxthread.cpp       # requires tests/data/sample.mp4
```

**模块依赖方向**：`app → {player, streaming, editor, merge, filter} → output → common`。`common` 不依赖任何模块，`output`（MuxThread、LocalRecorder）只依赖 `common`；`player` 和 `streaming` 都通过 `output` 输出，彼此不直接依赖；业务模块不能反过来依赖 `app`。现有的其他跨模块依赖：`editor` / `merge` / `filter`（面板）→ `player`（PlayerController）；`player` → `filter`（VideoDecodeThread 内的 FilterGraph），与 FilterPanel → PlayerController 构成 player ↔ filter 双向依赖，新代码不要再加深。新增文件放进对应模块目录，并同步顶层 `CMakeLists.txt` 和 `RambosPlayer.pro`（新增模块目录时还要加进 `RAMBOS_SRC_MODULES` 和 `.pro` 的 `INCLUDEPATH`）。

Generate the test video once with:
```bash
ffmpeg -f lavfi -i "testsrc=duration=2:size=320x240:rate=25" \
       -f lavfi -i "sine=frequency=440:duration=2" \
       -c:v libx264 -c:a aac -shortest tests/data/sample.mp4
```

## Implementation Order

### Core Player (completed)

Followed the TDD plan in `docs/superpowers/plans/2026-04-26-rambos-player-core.md`:

1. Project scaffold (`RambosPlayer.pro`, `main.cpp`, `tests/tests.pro`)
2. `FrameQueue<T>` — write tests first, then implement
3. `AVSync` — write tests first, then implement
4. `DemuxThread` — write tests first, then implement
5. `VideoDecodeThread` — compile verification only (integration tested in Task 8)
6. `AudioDecodeThread` — compile verification only
7. `VideoRenderer` — manual integration test
8. `PlayerController` — wires all components
9. `MainWindow` — UI, then manual end-to-end checklist
10. Final integration: run all unit tests + end-to-end checklist

### HTTP-MPEG-TS Streaming Pipeline (completed)

Extra streaming pipeline built on top of the core decoder:

1. `StreamDecoder` — redecode demuxed packets to raw AVFrames
2. `EncodeThread` / `AudioEncodeThread` — libx264 + AAC re-encoding with sentinel-based seek
3. `MpegTsServer` — HTTP server + MPEG-TS muxer + client broadcast
4. `StreamPipeline` — lifecycle wiring of all streaming components
