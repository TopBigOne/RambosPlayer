#pragma once

#include <atomic>
#include <chrono>
#include <mutex>

// 音视频同步时钟。AudioDecodeThread 持续调用 setAudioClock 更新主时钟，
// VideoRenderer 通过 videoDelay 获取当前帧应等待的毫秒数；
// 视频落后超过 400 ms 时返回 0，调用方应直接丢帧。
// 没有音轨的本地文件没人推进音频时钟，改用外部时钟（enableExternalClock）：
// 时钟 = 基准 PTS + 播放后经过的挂钟时间，暂停时冻结，seek（setAudioClock）重设基准，
// 走到文件结尾（endPts）后停住，和音频放完时钟不再前进的行为一致。
// 开启和每次 seek 后时钟先停在基准值，等 VideoRenderer 显示出第一帧（framePresented）
// 再从该帧 PTS 开始走，避免解码首帧的耗时让画面一开始就落后于时钟。
class AVSync {
public:
    AVSync();

    void setAudioClock(double pts);   // 音频模式：直接设置时钟；外部时钟模式：重设基准（seek）
    double audioClock() const;        // 当前主时钟（秒），未设置时为负值
    double videoDelay(double videoPts) const;

    // 切到外部时钟模式，从 startPts 开始、到 endPts 停住（endPts < 0 表示不设上限），初始为暂停
    void enableExternalClock(double startPts, double endPts = -1.0);
    void disableExternalClock();                // 回到音频时钟模式，时钟重置为 -1
    void setPaused(bool paused);                // 外部时钟模式下暂停 / 恢复走时；音频模式下无效
    bool externalClockEnabled() const { return m_external.load(std::memory_order_relaxed); }
    // 外部时钟模式下，开启 / seek 后显示出第一帧时由 VideoRenderer 调用：以该帧 PTS 为基准开始走时；
    // 不在等首帧（或音频模式）时无效
    void framePresented(double pts);
    bool waitingForFrame() const;               // 外部时钟是否停在基准值等首帧显示

private:
    using Clock = std::chrono::steady_clock;

    double externalNowLocked() const;  // 外部时钟当前值，调用方须持有 m_extMtx

    static constexpr double kDropThresholdSec = 0.4;

    std::atomic<double> m_clock;              // 音频时钟（秒），由 AudioDecodeThread / seek 设置
    std::atomic<bool>   m_external{false};    // 是否处于外部时钟模式
    mutable std::mutex  m_extMtx;             // 保护下面五个外部时钟字段（GUI 线程写，渲染 / 位置定时器读）
    double              m_extBase = 0.0;      // 外部时钟基准 PTS（秒）：最近一次 seek / 暂停时的时钟值
    Clock::time_point   m_extStart;           // 基准对应的挂钟时刻（运行中有效）
    bool                m_extPaused = true;   // 外部时钟是否暂停
    double              m_extEnd = -1.0;      // 外部时钟上限（文件结尾 PTS，秒），< 0 表示不限
    bool                m_extWaitFrame = false; // 开启 / seek 后还没显示出帧：时钟停在基准值不走
};
