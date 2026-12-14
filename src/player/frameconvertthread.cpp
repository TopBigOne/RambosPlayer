#include "frameconvertthread.h"
#include <QDebug>
#include <algorithm>

extern "C" {
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

// 析构：确保线程已退出再释放 sws 上下文
FrameConvertThread::~FrameConvertThread() {
    stop();
    wait();
    sws_freeContext(sws_);
}

// 清除停止标志；队列的 reset 由 PlayerController 负责
void FrameConvertThread::reset() {
    abort_.store(false, std::memory_order_relaxed);
}

// 置停止标志并中止两条队列：阻塞在 tryPop / push 上的 run() 立刻返回
void FrameConvertThread::stop() {
    abort_.store(true, std::memory_order_relaxed);
    if (inputQueue_)  inputQueue_->abort();
    if (outputQueue_) outputQueue_->abort();
}

// 主循环：取帧 → 转格式 → 推给渲染器。nullptr 是解码线程转发过来的 seek flush 记号：
// 记号之前的帧都已经推进输出队列，这里清空输出队列就把旧位置的帧全部丢掉了，
// 清空之后才加计数（release），渲染器读到新计数时队列里只剩新位置的帧（#060）
void FrameConvertThread::run() {
    qInfo() << "FrameConvertThread::run start";
    while (!abort_.load(std::memory_order_relaxed)) {
        AVFrame* frame = nullptr;
        if (!inputQueue_->tryPop(frame, 20)) continue;
        if (!frame) {
            AVFrame* tmp;
            while (outputQueue_->tryPop(tmp, 0)) av_frame_free(&tmp);
            seekMarkers_.fetch_add(1, std::memory_order_release);
            continue;
        }
        outputQueue_->push(toRenderFormat(frame));
    }
    qInfo() << "FrameConvertThread::run finished";
}

// 渲染器在 GUI 线程把帧转成 RGB32，8-bit YUV420P / NV12 有快速路径；10-bit 等格式只能走通用慢路径，
// 8K 每帧约 50ms（#057）。这里先转成 8-bit YUV420P：渲染输出本来就是 8-bit RGB，不损失显示画质。
// 8K P010 单线程 sws 约 27ms，开多线程（sws 的 threads 选项，按行切片并行）约 7ms。
// 转换成功返回新帧并释放 in；已是 YUV420P / NV12 或转换失败时原样返回
AVFrame* FrameConvertThread::toRenderFormat(AVFrame* in) {
    if (in->format == AV_PIX_FMT_YUV420P || in->format == AV_PIX_FMT_NV12)
        return in;

    const AVPixelFormat fmt = (AVPixelFormat)in->format;
    if (!sws_ || fmt != swsSrcFmt_ || in->width != swsW_ || in->height != swsH_) {
        sws_freeContext(sws_);
        sws_ = sws_alloc_context();
        if (!sws_) return in;
        const int threads = std::min(QThread::idealThreadCount(), 8);
        av_opt_set_int(sws_, "srcw", in->width, 0);
        av_opt_set_int(sws_, "srch", in->height, 0);
        av_opt_set_int(sws_, "src_format", fmt, 0);
        av_opt_set_int(sws_, "dstw", in->width, 0);
        av_opt_set_int(sws_, "dsth", in->height, 0);
        av_opt_set_int(sws_, "dst_format", AV_PIX_FMT_YUV420P, 0);
        av_opt_set_int(sws_, "sws_flags", SWS_BILINEAR, 0);
        av_opt_set_int(sws_, "threads", threads, 0);
        if (sws_init_context(sws_, nullptr, nullptr) < 0) {
            sws_freeContext(sws_);
            sws_ = nullptr;
            return in;
        }
        swsSrcFmt_ = fmt;
        swsW_ = in->width;
        swsH_ = in->height;
        qInfo() << "FrameConvertThread: converting" << fmt << "-> yuv420p, sws threads =" << threads;
    }

    AVFrame* out = av_frame_alloc();
    if (!out) return in;
    out->format = AV_PIX_FMT_YUV420P;
    out->width  = in->width;
    out->height = in->height;
    if (av_frame_get_buffer(out, 0) < 0 || sws_scale_frame(sws_, out, in) < 0) {
        av_frame_free(&out);
        return in;
    }
    av_frame_copy_props(out, in);
    av_frame_free(&in);
    return out;
}
