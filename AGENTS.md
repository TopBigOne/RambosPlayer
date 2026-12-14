# AGENTS.md

本文件为 Codex 等编码代理提供项目级工作约定。除非用户有明确新指令，否则修改本仓库时遵守以下规则。

## Project Overview

RambosPlayer 是一个基于 C++17、Qt 5 / Qt 6（Mac Qt 6 / RK3588 板子 5.15.8 / Windows 5.14.2）和 FFmpeg 7.x（代码要求 ≥ 5.1）的多线程多媒体处理工具箱。日常在 Mac 上原生开发运行，同一份代码交叉编译到正点原子 RK3588 板子上运行，原有的 Windows 构建保持可用。项目目标是覆盖 FFmpeg 全链路实战，包括播放、硬件解码、滤镜、推流、本地录制和无损剪辑。

当前仓库已有完整源码、测试、文档和打包脚本，不是空项目。项目历史上使用 Claude Code 开发，`CLAUDE.md` 中的规则仍有参考价值，但其中“no source code exists yet / all phases pending”的项目状态已过期。

## Key Documents

- `readme.md`：项目功能、架构、环境和使用说明。
- `CLAUDE.md`：历史开发约定和 Claude Code 工作流说明。
- `docs/plan/DEVPLAN.md`：阶段计划与任务状态。
- `docs/plan/BUGFIX-LOG.md`：计划外 bug 修复记录。
- `docs/superpowers/README.md`：TDD / Superpowers 相关计划索引。
- `docs/interview/interview-claude-code-workflow.md`：开发过程、架构决策和面试说明。

## Build And Test

项目有三个构建环境：Mac 原生（日常开发，Qt 6）、正点原子 ATK-DLRK3588 板子（RK3588，Linux 5.10 Buildroot，Qt 5.15，在 Mac 或 x86_64 Linux 主机上交叉编译），以及原有的 Windows 桌面（Qt 5.14）。Qt 5 / Qt 6 的 API 差异统一放在 `src/common/qtcompat.h`，CMake 里写 `Qt${QT_VERSION_MAJOR}::Xxx`。

### macOS 原生（Qt 6）

- 依赖：`brew install qt x264 openssl@3 srt nasm pkg-config`
- 编 FFmpeg 7.0（第一次）：`scripts/macos/build_ffmpeg_mac.sh`，输出 `~/mac-deps/ffmpeg7`
- Configure / Build：`cmake --preset mac && cmake --build --preset mac`，输出 `build-mac/`
- 运行：在项目根执行 `build-mac/RambosPlayer`（日志写到 `./logs/`）
- 单元测试：先 `cmake --build build-mac --target <TstXxx ...>`，再 `QT_QPA_PLATFORM=offscreen ctest --preset mac`

### Windows（VSCode + CMake Tools）

- Configure：`cmake --preset default`
- Build Debug：`cmake --build build --config Debug`
- Build Release：`cmake --build build --config Release`
- Run tests：`ctest --test-dir build --config Debug --output-on-failure`

关键环境：

- Qt：`E:\Qt\Qt5.14.2\5.14.2\msvc2017_64`
- FFmpeg：vcpkg toolchain（7.x），注意实际路径可能在不同文档中出现 `D:\vcpkg` 或 `E:\vcpkg`，以本机 `CMakePresets.json` 和用户环境为准。
- Compiler：MSVC 2017 x64
- CMake：3.16+

### RK3588 交叉编译（Mac + OrbStack `rk-dev`，或 x86_64 Linux 主机）

- 编 FFmpeg（ffmpeg-rockchip 7.0 + OpenSSL 3 + x264，第一次或换版本时）：`scripts/rk3588/build_ffmpeg_rk.sh`
- Configure / Build：`cmake --preset rk3588-mac && cmake --build --preset rk3588-mac`（Linux 主机用 `rk3588-linux`），输出 `build-rk3588/`
- 部署并在板子上运行：`scripts/rk3588/run_on_board.sh`（adb，USB 连接）
- 单元测试只能在板子上跑：`scripts/rk3588/run_on_board.sh --test all`

关键点（细节见 `CLAUDE.md` 的 RK3588 一节）：

- 工具链文件 `cmake/rk3588-toolchain.cmake`（Mac / Linux 通用），RK3588 专用的编译 / 链接设置在 `cmake/RK3588.cmake`。
- 板子 glibc 2.37 比 sysroot 旧：编出来的程序和库不能有 `GLIBC_2.38` 符号（`scripts/rk3588/glibc237_*` 已处理）。
- 代码要求 FFmpeg ≥ 5.1；不要用 sysroot 里自带的 FFmpeg 4.4。

## Source Layout

- `src/`：主程序源码，按功能模块分目录：`app/`（入口、主窗口）、`common/`（FrameQueue、日志、Qt 5/6 兼容层等基础设施）、`output/`（MuxThread、LocalRecorder 输出端）、`player/`（播放 / 拉流管线）、`filter/`（滤镜）、`streaming/`（推流）、`editor/`（剪辑）、`merge/`（合并 / 混音）、`resources/`（图标、样式表、前端播放脚本）。各模块目录都在 include 路径里，`#include` 不带目录前缀；新增文件放进对应模块目录。
- `tests/`：Qt Test 单元测试和测试数据。
- `docs/`：设计文档、架构图、计划、日志和文章资料。
- `release/`：打包脚本、发布说明和分发依赖。
- `build/`：CMake 构建输出，通常不应手动编辑。
- `logs/`：运行日志，排查崩溃和运行问题时优先查看最新日期。

## Coding Rules

- UI 控件布局必须在 `.ui` 文件中用 Qt Designer 维护，`.cpp` 只负责信号连接和业务逻辑。
- 新增 `.cpp`、`.h` 或 `.ui` 文件时，必须同步更新 `RambosPlayer.pro` 的 `SOURCES`、`HEADERS` 或 `FORMS`，并检查 CMake 配置是否也需要同步。
- 头文件中每个类定义前必须有简短中文注释，说明职责、驱动方式和关键行为。
- 头文件 `private:` 区块中每个成员变量必须有行尾中文注释，说明用途。
- 源文件中每个函数定义前必须有中文注释，说明职责和关键行为；非显而易见的逻辑要解释原因。
- 代码风格优先跟随现有文件，不做无关重构。
- 不要改动用户已有的未提交变更，除非该变更与当前任务直接相关且必须协同修改。

## Bug And Crash Rules

- 开发计划之外发现并修复的问题，修复完成后必须追加到 `docs/plan/BUGFIX-LOG.md`，按已有模板填写日期、现象、根因、修复方案和涉及文件。
- 程序崩溃时，第一步读取 `<exe>/logs/rambos_*.log`，根据崩溃前最后一条日志缩小范围。
- Windows：如果同目录存在 `crash_*.dmp`，提示用户用 WinDbg 或 Visual Studio 加载，并匹配 `.pdb` 查看调用栈。
- macOS / RK3588：Logger 注册了致命信号处理器，崩溃时日志末尾有 `*** CRASH: SIGSEGV ***` 和调用栈。RK3588 日志在板子 `/userdata/rambos/logs/`（`adb shell` / `adb pull` 读取），主程序帧形如 `RambosPlayer(+0x2cdf0)`，用工具链的 `addr2line -Cfe build-rk3588/RambosPlayer 0x2cdf0` 还原；退出码 139 段错误、134 abort、143 被 kill。见 `docs/guide/LOGGING.md`。
- 不要在未读日志的情况下直接猜测崩溃原因并改代码。

## Diagram Rules

生成 HTML/SVG 图表时遵守：

- 不使用 bash heredoc 传 Python 代码。
- SVG 文本节点必须转义：`&` -> `&amp;`，`<` -> `&lt;`，`>` -> `&gt;`。
- 生成后必须用 XML parser 验证 SVG 合法性。
- 临时脚本用完即删，不留在 `docs/` 目录。

## Git Rules

- 不主动 commit，只有用户明确说“提交”时才提交。
- 用户验收后统一 commit，不按小步骤拆分。
- commit 信息必须使用中文。
- 提交前确认代码、测试、进度文档和面试文档是否需要同步更新。

