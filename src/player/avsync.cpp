#include "avsync.h"

// 初始化为 -1：表示时钟尚未设置（未开始播放）
AVSync::AVSync()
    : m_clock(-1.0)
{}

// 音频模式下直接写入时钟；外部时钟模式下把它当作 seek：以 pts 为新基准，
// 停在 pts 等 seek 后的第一帧显示出来再走（解码关键帧要时间，先走的话画面一出来就落后）
void AVSync::setAudioClock(double pts)
{
    if (m_external.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lk(m_extMtx);
        m_extBase      = pts;
        m_extStart     = Clock::now();
        m_extWaitFrame = true;
        return;
    }
    m_clock.store(pts, std::memory_order_relaxed);
}

// 返回当前主时钟：外部时钟模式按基准 + 经过的挂钟时间计算，否则返回音频时钟
double AVSync::audioClock() const
{
    if (m_external.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lk(m_extMtx);
        return externalNowLocked();
    }
    return m_clock.load(std::memory_order_relaxed);
}

// 外部时钟当前值：暂停或等首帧时就是基准值，运行时加上自基准时刻以来经过的挂钟秒数；
// 设了上限时停在文件结尾，否则播放结束后时钟会随挂钟无限累加（进度显示 02:51 / 00:29）
double AVSync::externalNowLocked() const
{
    double now = m_extBase;
    if (!m_extPaused && !m_extWaitFrame) {
        std::chrono::duration<double> elapsed = Clock::now() - m_extStart;
        now += elapsed.count();
    }
    if (m_extEnd >= 0.0 && now > m_extEnd) now = m_extEnd;
    return now;
}

// 切到外部时钟模式（没有音轨的本地文件，#059）。初始为暂停，由 PlayerController::play() 解除；
// 同时等第一帧显示后才开始走（#060）
void AVSync::enableExternalClock(double startPts, double endPts)
{
    std::lock_guard<std::mutex> lk(m_extMtx);
    m_extEnd       = endPts;
    m_extBase      = startPts;
    m_extStart     = Clock::now();
    m_extPaused    = true;
    m_extWaitFrame = true;
    m_external.store(true, std::memory_order_relaxed);
}

// 回到音频时钟模式（打开有音轨的文件或网络流时调用），时钟重置为"未设置"
void AVSync::disableExternalClock()
{
    m_external.store(false, std::memory_order_relaxed);
    m_clock.store(-1.0, std::memory_order_relaxed);
}

// 外部时钟模式下暂停 / 恢复：暂停时把当前值固化为基准，恢复时从现在重新计时
void AVSync::setPaused(bool paused)
{
    if (!m_external.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lk(m_extMtx);
    if (paused == m_extPaused) return;
    if (paused) m_extBase = externalNowLocked();
    m_extStart  = Clock::now();
    m_extPaused = paused;
}

// 开启 / seek 后第一帧显示出来：以该帧 PTS 为基准，从现在开始走时（暂停中则停在该帧）。
// 用帧 PTS 而不是 seek 目标做基准：seek 落在目标前的关键帧附近，显示的帧可能略早于目标，
// 以它为准画面和时钟才是对齐的（#060）
void AVSync::framePresented(double pts)
{
    if (!m_external.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lk(m_extMtx);
    if (!m_extWaitFrame) return;
    m_extBase      = pts;
    m_extStart     = Clock::now();
    m_extWaitFrame = false;
}

// 外部时钟是否停在基准值等首帧（音频模式恒为 false）
bool AVSync::waitingForFrame() const
{
    if (!m_external.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lk(m_extMtx);
    return m_extWaitFrame;
}

// 视频帧相对主时钟的等待毫秒数；落后超过阈值返回 0（调用方丢帧），超前上限 1 秒
double AVSync::videoDelay(double videoPts) const
{
    double audio = audioClock();
    if (audio < 0.0)
        return 0.0;

    double diff = videoPts - audio;   // 正值：视频超前；负值：视频落后

    if (diff < -kDropThresholdSec)
        return 0.0;                   // 落后过多，丢帧

    if (diff <= 0.0)
        return 0.0;                   // 轻微落后或同步，立即渲染

    // 视频超前：返回等待毫秒数，上限 1 秒
    return diff * 1000.0 < 1000.0 ? diff * 1000.0 : 1000.0;
}
