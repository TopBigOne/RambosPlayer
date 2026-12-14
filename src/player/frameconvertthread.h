#pragma once
#include <QThread>
#include <atomic>
#include "framequeue.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}
struct SwsContext;

// 视频帧格式转换线程：位于 VideoDecodeThread 和 VideoRenderer 之间。
// 渲染器只对 8-bit YUV420P / NV12 有快速路径，10-bit（硬解 P010、软解 yuv420p10le）等格式
// 在这里用多线程 sws 转成 YUV420P，其余格式原样转发。从解码线程拆出来是为了流水线并行：
// 8K 10-bit 硬解时"解码 + 拷出显存"约 15ms、转换约 7ms，同一线程串行 22ms 只有 45fps。
// 收到 nullptr（seek flush 记号）时清空输出队列再把记号计数加一，渲染器据此丢弃旧帧（#060）。
class FrameConvertThread : public QThread {
    Q_OBJECT
public:
    ~FrameConvertThread() override;

    void setInputQueue(FrameQueue<AVFrame*>* q)  { inputQueue_  = q; }
    void setOutputQueue(FrameQueue<AVFrame*>* q) { outputQueue_ = q; }
    void reset();   // 打开新文件、start() 之前调用：清除停止标志
    void stop();    // 置停止标志并中止两条队列，唤醒阻塞中的 run()

    // 已处理的 seek flush 记号个数：处理记号时先清空输出队列再加一（release）
    const std::atomic<uint64_t>* seekMarkerCounter() const { return &seekMarkers_; }

protected:
    void run() override;

private:
    AVFrame* toRenderFormat(AVFrame* in);   // 非 YUV420P / NV12 的帧转成 YUV420P；失败时原样返回

    FrameQueue<AVFrame*>* inputQueue_  = nullptr; // 输入：解码线程输出的帧（可能是 10-bit）
    FrameQueue<AVFrame*>* outputQueue_ = nullptr; // 输出：渲染器读取的帧队列
    std::atomic<bool> abort_{false};              // 停止标志
    std::atomic<uint64_t> seekMarkers_{0};        // 已处理的 seek 记号个数（清空输出队列之后才加一）
    SwsContext* sws_ = nullptr;                   // → YUV420P 的多线程转换上下文
    AVPixelFormat swsSrcFmt_ = AV_PIX_FMT_NONE;   // sws_ 对应的源格式，格式 / 尺寸变了就重建
    int swsW_ = 0, swsH_ = 0;                     // sws_ 对应的源尺寸
};
