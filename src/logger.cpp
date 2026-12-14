#include "logger.h"
#include "qtcompat.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QMutex>
#include <QTextStream>

Q_LOGGING_CATEGORY(lcTrace, "rambos.trace", QtDebugMsg)

#ifdef Q_OS_WIN
#  include <windows.h>
#  include <dbghelp.h>
#else
#  include <csignal>
#  include <execinfo.h>
#  include <unistd.h>
#endif

// ---------- 模块级静态状态 ----------
static QMutex      s_mutex;
static QFile       s_file;
static QTextStream s_stream;   // 绑定到 s_file
static bool        s_streamReady = false;
static QString     s_logDir;   // 日志目录（Windows 同时用于存放 minidump）

// ---------- Windows 崩溃处理器 ----------
#ifdef Q_OS_WIN
// 不在崩溃处理器里加锁——崩溃可能发生在持锁路径上，强行加锁会死锁。
// 直接调用底层 flush，接受极低概率的日志尾部撕裂。
static LONG WINAPI crashHandler(EXCEPTION_POINTERS* ep)
{
    // 刷新日志缓冲，尽量保留崩溃前的输出
    if (s_streamReady) {
        s_stream.flush();
        s_file.flush();
    }

    // 生成 minidump 到日志目录
    if (!s_logDir.isEmpty()) {
        QString stamp  = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
        QString dmpPath = s_logDir + "/crash_" + stamp + ".dmp";

        HANDLE hFile = CreateFileW(
            dmpPath.toStdWString().c_str(),
            GENERIC_WRITE, 0, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (hFile != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION mei;
            mei.ThreadId          = GetCurrentThreadId();
            mei.ExceptionPointers = ep;
            mei.ClientPointers    = FALSE;
            MiniDumpWriteDump(
                GetCurrentProcess(), GetCurrentProcessId(),
                hFile, MiniDumpNormal, &mei, nullptr, nullptr);
            CloseHandle(hFile);
        }
    }

    return EXCEPTION_EXECUTE_HANDLER;
}
#else // !Q_OS_WIN

// ---------- macOS / Linux（RK3588）崩溃信号处理器 ----------
static char s_altStack[64 * 1024];   // 备用信号栈：栈溢出导致的 SIGSEGV 也能跑处理器

// 只用 async-signal-safe 的 write 输出一段 C 字符串
static void writeStr(int fd, const char* s)
{
    size_t n = 0;
    while (s[n]) ++n;
    ssize_t r = ::write(fd, s, n);
    (void)r;
}

// 致命信号处理：刷新日志缓冲，把信号名和调用栈写进日志文件和 stderr，再按默认行为重新触发信号
// （进程照常以 139/134 等退出码结束，gdb / core dump 也不受影响）。
// 和 Windows 版一样不加锁——崩溃可能发生在持锁路径上，强行加锁会死锁；接受极低概率的日志尾部撕裂。
// 调用栈里主程序的帧形如 RambosPlayer(+0x1a2b3c)，还原到源码行：
//   RK3588：aarch64-buildroot-linux-gnu-addr2line -Cfe build-rk3588/RambosPlayer 0x1a2b3c
//   macOS： atos -o build-mac/RambosPlayer -l <加载地址> <地址>（macOS 的帧直接带函数名 + 偏移）
static void crashSignalHandler(int sig)
{
    const char* name = "UNKNOWN";
    switch (sig) {
    case SIGSEGV: name = "SIGSEGV"; break;
    case SIGABRT: name = "SIGABRT"; break;
    case SIGBUS:  name = "SIGBUS";  break;
    case SIGFPE:  name = "SIGFPE";  break;
    case SIGILL:  name = "SIGILL";  break;
    }

    if (s_streamReady) {
        s_stream.flush();
        s_file.flush();
    }

    void* frames[64];
    int n = backtrace(frames, 64);
    int fds[2] = { s_streamReady ? s_file.handle() : -1, STDERR_FILENO };
    for (int fd : fds) {
        if (fd < 0) continue;
        writeStr(fd, "\n*** CRASH: ");
        writeStr(fd, name);
        writeStr(fd, " ***\n");
        backtrace_symbols_fd(frames, n, fd);
    }

    ::signal(sig, SIG_DFL);
    ::raise(sig);
}

// 注册 SIGSEGV / SIGABRT / SIGBUS / SIGFPE / SIGILL 的处理器，并预先调用一次 backtrace()
// 让 unwind 库提前加载（首次调用可能 malloc，崩溃时再加载不安全）
static void installCrashHandler()
{
    stack_t ss {};
    ss.ss_sp    = s_altStack;
    ss.ss_size  = sizeof(s_altStack);
    sigaltstack(&ss, nullptr);

    void* warm[1];
    backtrace(warm, 1);

    struct sigaction sa {};
    sa.sa_handler = crashSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_ONSTACK | SA_RESETHAND;
    for (int sig : { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL })
        sigaction(sig, &sa, nullptr);
}
#endif // Q_OS_WIN

// ---------- Logger 实现 ----------

// 初始化日志系统：创建日志目录、打开日志文件、注册消息处理器和崩溃处理器
void Logger::install(const QString& logDir)
{
    QString dir = logDir;
    if (dir.isEmpty())
        dir = QDir::currentPath() + "/logs";  // cwd：Windows / Mac 在项目根（launch.json / 直接运行），板子上是 /userdata/rambos

    QDir().mkpath(dir);
    s_logDir = dir;

    QString stamp   = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString logPath = dir + "/rambos_" + stamp + ".log";

    s_file.setFileName(logPath);
    if (s_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        // 手动写 UTF-8 BOM（显式长度，避免 strlen 歧义）
        QByteArray bom("\xEF\xBB\xBF", 3);
        s_file.write(bom);
        s_stream.setDevice(&s_file);
        qtcompat::setUtf8(s_stream);
        s_streamReady = true;
    }

    qInstallMessageHandler(messageHandler);

    // 日志级别规则：
    //   默认：*.debug=false — 只保留 Info/Warning/Critical，日志文件安静
    //   启用 trace：$env:QT_LOGGING_RULES="rambos.trace=true"
    QString rules = "*.debug=false";
    QString envRules = qEnvironmentVariable("QT_LOGGING_RULES");
    if (!envRules.isEmpty())
        rules += "\n" + envRules;
    QLoggingCategory::setFilterRules(rules);

#ifdef Q_OS_WIN
    SetUnhandledExceptionFilter(crashHandler);
#else
    installCrashHandler();
#endif

    qInfo() << "Logger started:" << logPath;
}

// 刷新并关闭日志文件，在 app.exec() 返回后调用
void Logger::flush()
{
    QMutexLocker lk(&s_mutex);
    if (s_streamReady) {
        s_stream.flush();
        s_file.flush();
        s_file.close();
        s_streamReady = false;
    }
}

// Qt 消息回调：格式化消息并追加到日志文件，同时输出到 stderr
void Logger::messageHandler(QtMsgType type,
                             const QMessageLogContext& ctx,
                             const QString& msg)
{
    const char* level = "DEBUG";
    switch (type) {
    case QtDebugMsg:    level = "DEBUG";    break;
    case QtInfoMsg:     level = "INFO";     break;
    case QtWarningMsg:  level = "WARNING";  break;
    case QtCriticalMsg: level = "CRITICAL"; break;
    case QtFatalMsg:    level = "FATAL";    break;
    }

    // 只保留文件名，去掉完整路径
    QString srcFile = ctx.file
        ? QString(ctx.file).section('\\', -1).section('/', -1)
        : QString();
    QString location = srcFile.isEmpty()
        ? QString()
        : QString(" %1:%2").arg(srcFile).arg(ctx.line);

    QString entry = QString("[%1] [%2]%3 %4")
        .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz"))
        .arg(level)
        .arg(location)
        .arg(msg);

    {
        QMutexLocker lk(&s_mutex);
        if (s_streamReady) {
            s_stream << entry << '\n';
            s_stream.flush(); // 每条立即 flush，崩溃不丢日志
        }
    }

    // qFatal 必须终止进程，确保 flush 后再 abort
    if (type == QtFatalMsg) {
        Logger::flush();
        abort();
    }
}
