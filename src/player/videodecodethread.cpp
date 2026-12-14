#include "videodecodethread.h"
#include "hwaccel.h"
#include <QDebug>
#include <QFileInfo>

extern "C" {
#include <libavutil/avutil.h>
#include <libavutil/hwcontext.h>
#include <libavformat/avformat.h>
}

VideoDecodeThread::~VideoDecodeThread() {
    stop(); wait();
    if (codecCtx_) avcodec_free_context(&codecCtx_);
}

// 根据 codec_id 查找并打开解码器，同时以直通模式初始化 FilterGraph。
// 若 hwEnabled 为 true：Windows 下尝试创建 D3D11VA 硬解设备、macOS 下创建 VideoToolbox 设备，绑定到解码上下文；
// Linux/ARM 下按 codec_id 直接选用 h264_rkmpp/hevc_rkmpp（codec-level 硬解，无需 hw_device_ctx）。
// 硬解不可用或创建/绑定失败时静默回退到软解（qWarning 记日志）；
// Linux 下 rkmpp 解码器 avcodec_open2 失败（MPP 不支持的像素格式等）也会回退软解。
bool VideoDecodeThread::init(AVCodecParameters* params, bool hwEnabled) {
    abort_.store(false, std::memory_order_relaxed);

    const AVCodec* codec = nullptr;

#ifdef Q_OS_LINUX
    // Linux/ARM：RKMPP 是 codec-level 硬解，直接按 codec_id 换用 *_rkmpp 解码器即可，
    // 不需要也不能设置 hw_device_ctx。
    if (hwEnabled) {
        const char* rkmppName = nullptr;
        if (params->codec_id == AV_CODEC_ID_H264)      rkmppName = "h264_rkmpp";
        else if (params->codec_id == AV_CODEC_ID_HEVC) rkmppName = "hevc_rkmpp";
        if (rkmppName) {
            codec = avcodec_find_decoder_by_name(rkmppName);
            if (codec) hwAccel_ = true;
            else qWarning() << "VideoDecodeThread:" << rkmppName << "不可用，回退软解";
        }
    }
#endif
    if (!codec) codec = avcodec_find_decoder(params->codec_id);
    if (!codec) return false;
    codecCtx_ = avcodec_alloc_context3(codec);
    if (!codecCtx_) return false;
    if (avcodec_parameters_to_context(codecCtx_, params) < 0) return false;

    // 保存时间基，供外部查询
    if (params->width > 0 && params->height > 0)
        timeBase_ = {1, 25};  // 默认值，后续由 PlayerController 覆盖

#ifdef Q_OS_MACOS
    // macOS：VideoToolbox 硬解。绑定设备上下文后 FFmpeg 默认的 get_format 会选 AV_PIX_FMT_VIDEOTOOLBOX，
    // 8-bit 片源拷出为 NV12、10-bit 为 P010（由 FrameConvertThread 转 8-bit）。
    // 没有让 VideoToolbox 直接输出 NV12：实测 8K 10-bit 硬件里转 8-bit 后解码只有 39fps，输出 P010 有 66fps
    if (hwEnabled) {
        HWAccel hw;
        if (hw.create(AV_HWDEVICE_TYPE_VIDEOTOOLBOX)) {
            codecCtx_->hw_device_ctx = av_buffer_ref(hw.deviceCtx());
            hwAccel_ = true;
        } else {
            qWarning() << "VideoDecodeThread: VideoToolbox 设备创建失败，回退软解";
        }
    }
#endif

#ifdef _WIN32
    // 尝试 D3D11VA 硬件加速
    if (hwEnabled) {
        HWAccel hw;
        if (hw.create(AV_HWDEVICE_TYPE_D3D11VA)) {
            codecCtx_->hw_device_ctx = av_buffer_ref(hw.deviceCtx());
            hwAccel_ = true;
        } else {
            qWarning() << "VideoDecodeThread: D3D11VA 设备创建失败，回退软解";
        }
    }
#endif

    if (!hwAccel_) applySoftwareThreading();
    int openRet = avcodec_open2(codecCtx_, codec, nullptr);
#ifndef _WIN32
    // rkmpp 解码器能找到不代表能打开：MPP 不支持的格式（如 H.264 High 4:4:4 / yuv444p）
    // 会在 avcodec_open2 时失败。此时销毁上下文，换回 FFmpeg 软解重新打开。
    if (openRet < 0 && hwAccel_) {
        qWarning() << "VideoDecodeThread:" << codec->name << "打开失败，回退软解";
        avcodec_free_context(&codecCtx_);
        hwAccel_ = false;
        codec = avcodec_find_decoder(params->codec_id);
        if (!codec) return false;
        codecCtx_ = avcodec_alloc_context3(codec);
        if (!codecCtx_) return false;
        if (avcodec_parameters_to_context(codecCtx_, params) < 0) return false;
        applySoftwareThreading();
        openRet = avcodec_open2(codecCtx_, codec, nullptr);
    }
#endif
    if (openRet < 0) return false;

    // 初始化滤镜图为直通模式，后续由 rebuild 按需激活。
    // 放在 avcodec_open2 之后：要等硬解是否真正可用确定下来，才知道 buffersrc 用哪种像素格式。
    // 硬解时解码输出为硬件帧（D3D11VA 为 AV_PIX_FMT_D3D11，RKMPP 为 AV_PIX_FMT_DRM_PRIME），
    // 经 av_hwframe_transfer_data 后落地为 NV12（两者通用软解输出），
    // 必须用软解格式初始化 buffersrc，否则送帧时崩溃。
    AVPixelFormat filterFmt = hwAccel_ ? AV_PIX_FMT_NV12 : codecCtx_->pix_fmt;
    swFmt_ = AV_PIX_FMT_NONE;  // 重置，等首帧后由 run() 更新
    filterGraph_.init(codecCtx_->width, codecCtx_->height,
                      filterFmt, timeBase_, QString{});

    qInfo() << "VideoDecodeThread::init ok codec=" << codec->name
            << "size=" << params->width << "x" << params->height
            << "hw=" << hwAccel_ << "threads=" << codecCtx_->thread_count
            << "threadType=" << codecCtx_->active_thread_type << "lowDelay=" << lowDelay_;
    return true;
}

// 软解多线程：FFmpeg 的 AVCodecContext 默认 thread_count=1，即单线程解码。8K HEVC 60fps 这类
// 高码率片源单线程只能解约 24fps，远跟不上播放速度（#057），所以改为 thread_count=0（按 CPU 核数自动）。
// frame 多线程（每个线程解一帧）吞吐量高，但每多一个线程就多缓存一帧输出：按核数开 11 个线程时，
// 30fps 直播会多约 333ms 延迟。网络流（lowDelay_）折中只开 2 个线程：多 1 帧延迟（30fps 约 33ms），
// 吞吐量约翻倍，高分辨率直播流（编码时没切 slice）也不至于单线程跟不上。
// 硬解（D3D11VA / VideoToolbox / rkmpp）不走这里。
void VideoDecodeThread::applySoftwareThreading() {
    codecCtx_->thread_count = lowDelay_ ? 2 : 0;
    codecCtx_->thread_type  = FF_THREAD_FRAME | FF_THREAD_SLICE;
}

// 设置停止标志并 abort 两侧队列，解除 run() 阻塞
void VideoDecodeThread::stop() {
    abort_ = true;
    if (inputQueue_)  inputQueue_->abort();
    if (outputQueue_) outputQueue_->abort();
}

// 标记需要 flush，同时排空输出队列，唤醒可能阻塞在 push() 上的解码线程，
// 使其尽快返回到外层循环顶部处理 flush 标志，避免旧帧在 seek 后进入渲染器。
void VideoDecodeThread::flush() {
    flush_ = true;
    if (outputQueue_) {
        AVFrame* tmp;
        while (outputQueue_->tryPop(tmp, 0)) av_frame_free(&tmp);
    }
}

int VideoDecodeThread::width()  const { return codecCtx_ ? codecCtx_->width  : 0; }
int VideoDecodeThread::height() const { return codecCtx_ ? codecCtx_->height : 0; }
AVRational VideoDecodeThread::timeBase() const { return timeBase_; }

// 滤镜参数 setter（GUI 线程安全）
void VideoDecodeThread::setBrightness(float v)   { brightness_ = v; filterDirty_ = true; }
void VideoDecodeThread::setContrast(float v)     { contrast_   = v; filterDirty_ = true; }
void VideoDecodeThread::setSaturation(float v)   { saturation_ = v; filterDirty_ = true; }
void VideoDecodeThread::setWatermark(const QString& path) {
    // 诊断：直接用 avformat_open_input 测试 FFmpeg 能否访问该文件
    if (!path.isEmpty()) {
        QString fwd = path; fwd.replace('\\', '/');
        AVFormatContext* probe = nullptr;
        int r = avformat_open_input(&probe, fwd.toUtf8().constData(), nullptr, nullptr);
        if (r < 0) {
            char eb[128]; av_strerror(r, eb, sizeof(eb));
            qWarning() << "VideoDecodeThread::setWatermark avformat_open_input FAILED"
                       << fwd << "error:" << eb;
        } else {
            qInfo() << "VideoDecodeThread::setWatermark avformat_open_input OK" << fwd;
            avformat_close_input(&probe);
        }
    }
    { QMutexLocker lk(&watermarkMtx_); watermarkPath_ = path; }
    filterDirty_ = true;
}

// 从当前 atomic 参数拼接 FFmpeg 滤镜描述字符串。
// 亮度/饱和度用 hue，对比度用 colorbalance，水印用 movie+overlay。
QString VideoDecodeThread::buildFilterDesc() const {
    QStringList parts;
    float b = brightness_.load(std::memory_order_relaxed);
    float s = saturation_.load(std::memory_order_relaxed);

    // hue 滤镜：b=亮度(-10..10), s=饱和度(0..10)
    if (b != 0.0f || s != 1.0f)
        parts << QString("hue=b=%1:s=%2").arg(b, 0, 'f', 2).arg(s, 0, 'f', 2);

    // colorbalance 滤镜：用 midtones 做"对比度"效果
    float c = contrast_.load(std::memory_order_relaxed);
    if (c != 0.0f)
        parts << QString("colorbalance=rm=%1:gm=%1:bm=%1").arg(c, 0, 'f', 2);

    QMutexLocker lk(&watermarkMtx_);
    if (!watermarkPath_.isEmpty()) {
        if (!QFileInfo::exists(watermarkPath_)) {
            qWarning() << "VideoDecodeThread: watermark file not found:" << watermarkPath_;
        } else {
            QString fwdPath = watermarkPath_;
            fwdPath.replace('\\', '/');
            // Windows 盘符冒号需要两层转义穿透 FFmpeg 两道解析：
            //   Layer 1 av_get_token("[];,"): G\\:/ → 输出 G\:/ (\\ → \)
            //   Layer 2 av_set_options_string:  G\:/ → 输出 G:/  (\: → :)
            //   最终 movie filter 拿到 G:/path，avformat_open_input 正常打开。
            if (fwdPath.length() >= 2 && fwdPath[1] == ':')
                fwdPath.insert(1, "\\\\");  // 插入两个反斜杠（C++ 字面量 \\\\ = 两个字符 \\）
            QString filterStr = QString("movie=filename=%1[wm];[in][wm]overlay=10:10").arg(fwdPath);
            qInfo() << "VideoDecodeThread: watermark filter:" << filterStr;
            parts << filterStr;
        }
    }

    return parts.join(',');
}

// 主循环：取包 → send_packet → receive_frame → [滤镜] → clone 推入输出队列。
void VideoDecodeThread::run() {
    qInfo() << "VideoDecodeThread::run start";
    AVPacket* pkt = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVFrame* filtered = av_frame_alloc();

    while (!abort_) {
        // flush 处理：先用 avcodec_flush_buffers 清空解码器内部缓冲，
        // 再排空输出队列并释放帧（clear() 不释放 AVFrame* 会泄漏内存）。
        if (flush_.exchange(false)) {
            avcodec_flush_buffers(codecCtx_);
            AVFrame* tmp;
            while (outputQueue_->tryPop(tmp, 0)) av_frame_free(&tmp);
            qInfo() << "VideoDecodeThread: flush done";
        }

        // 滤镜重建
        if (filterEnabled_.load(std::memory_order_relaxed) && filterDirty_.exchange(false)) {
            QString desc = buildFilterDesc();
            filterGraph_.rebuild(desc);
            qInfo() << "VideoDecodeThread: filter rebuilt:" << desc;
        } else if (!filterEnabled_.load(std::memory_order_relaxed) && filterDirty_.exchange(false)) {
            filterGraph_.rebuild(QString{});
            qInfo() << "VideoDecodeThread: filter disabled (passthrough)";
        }

        if (!inputQueue_->tryPop(pkt, 20)) continue;
        // nullptr 是 DemuxThread::handleSeek 放进来的 flush 记号（#058）：它排在新位置第一个包之前，
        // 在这里清空解码器能保证旧位置的参考帧 / 在途帧被丢掉，而新位置的关键帧一定在清空之后才送入
        if (!pkt) {
            avcodec_flush_buffers(codecCtx_);
            AVFrame* tmp;
            while (outputQueue_->tryPop(tmp, 0)) av_frame_free(&tmp);
            // 记号继续往下传：FrameConvertThread 收到后清空渲染队列、更新 seek 记号计数（#060）
            outputQueue_->push(nullptr);
            qInfo() << "VideoDecodeThread: seek flush marker, decoder flushed";
            continue;
        }
        if (avcodec_send_packet(codecCtx_, pkt) < 0) {
            av_packet_free(&pkt); continue;
        }
        av_packet_free(&pkt);
        while (avcodec_receive_frame(codecCtx_, frame) == 0) {
            // flush 期间不向输出队列推帧，直接丢弃并退出内层循环，
            // 使外层循环尽快处理 flush 标志，防止旧帧进入渲染器。
            if (flush_.load(std::memory_order_relaxed)) {
                av_frame_unref(frame);
                break;
            }
            AVFrame* src = frame;
            AVFrame* swTmp = nullptr;
            // D3D11VA 输出 AV_PIX_FMT_D3D11，RKMPP 输出 AV_PIX_FMT_DRM_PRIME，VideoToolbox 输出 AV_PIX_FMT_VIDEOTOOLBOX，
            // 均为硬件帧，需经 av_hwframe_transfer_data 落地为软解帧才能送入滤镜/渲染。
            const bool isHwFrame = frame->format == AV_PIX_FMT_D3D11 || frame->format == AV_PIX_FMT_DRM_PRIME ||
                                   frame->format == AV_PIX_FMT_VIDEOTOOLBOX;
            // 硬解初始化失败时 FFmpeg 会自动退回软件像素格式，此时是单线程软解，8K 会很慢，记一条警告
            if (hwAccel_ && !isHwFrame && swFmt_ == AV_PIX_FMT_NONE) {
                swFmt_ = (AVPixelFormat)frame->format;
                qWarning() << "VideoDecodeThread: hw decoder produced software frames (format" << swFmt_
                           << "), hardware decoding not active for this stream";
            }
            if (hwAccel_ && isHwFrame) {
                swTmp = av_frame_alloc();
                if (av_hwframe_transfer_data(swTmp, frame, 0) >= 0) {
                    swTmp->pts     = frame->pts;
                    swTmp->pkt_dts = frame->pkt_dts;
                    src = swTmp;

                    // 首帧转换后确认实际软解格式（D3D11VA/RKMPP 通常为 NV12，10-bit 内容为 P010）。
                    // 若与滤镜初始化时假定的格式不符，更新格式并触发重建，避免送帧崩溃。
                    if (swFmt_ == AV_PIX_FMT_NONE) {
                        swFmt_ = (AVPixelFormat)swTmp->format;
                        qInfo() << "VideoDecodeThread: hw sw_format =" << swFmt_;
                        if (swFmt_ != filterGraph_.pixFmt()) {
                            filterGraph_.setPixFmt(swFmt_);
                            if (!filterGraph_.isEmpty()) filterDirty_ = true;
                        }
                    }
                } else {
                    qWarning() << "VideoDecodeThread: av_hwframe_transfer_data failed, skip frame"
                               << "pts" << frame->pts;
                    av_frame_free(&swTmp);
                    av_frame_unref(frame);
                    continue;
                }
            }

            // 滤镜处理或克隆
            AVFrame* out;
            if (filterEnabled_.load(std::memory_order_relaxed) && !filterGraph_.isEmpty()) {
                av_frame_unref(filtered);
                if (filterGraph_.process(src, filtered) >= 0)
                    out = av_frame_clone(filtered);
                else
                    out = av_frame_clone(src);  // 滤镜失败，回退原始帧
            } else {
                out = av_frame_clone(src);
            }
            outputQueue_->push(out);   // 10-bit 等格式由下游 FrameConvertThread 转成 8-bit

            if (swTmp) av_frame_free(&swTmp);
            av_frame_unref(frame);
        }
    }
    av_frame_free(&filtered);
    av_frame_free(&frame);
    filterGraph_.close();
    qInfo() << "VideoDecodeThread::run finished";
    emit finished();
}
