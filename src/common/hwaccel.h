// HWAccel: 硬件加速设备 RAII 封装
// 封装 FFmpeg AVHWDeviceContext 的创建与销毁。
// create() 尝试创建指定类型的硬件设备（如 D3D11VA），失败时返回 false。
// 析构函数自动释放设备上下文，无需手动清理。
#pragma once

extern "C" {
#include <libavutil/hwcontext.h>
}

// FFmpeg 硬件设备上下文的 RAII 封装：create() 按设备类型创建（D3D11VA / VideoToolbox），
// 解码器通过 av_buffer_ref(deviceCtx()) 持有自己的引用，本对象析构不影响已绑定的解码器。
// RKMPP 是 codec-level 硬解，不经过这里。
class HWAccel {
public:
    ~HWAccel() { destroy(); }

    bool create(AVHWDeviceType type);
    void destroy();

    AVBufferRef* deviceCtx() const { return deviceCtx_; }
    // 当前平台使用的硬解接口名，用于菜单显示：Windows D3D11VA / macOS VideoToolbox / Linux（RK3588）RKMPP
    static const char* platformName() {
#if defined(_WIN32)
        return "D3D11VA";
#elif defined(__APPLE__)
        return "VideoToolbox";
#else
        return "RKMPP";
#endif
    }
    bool isCreated() const { return deviceCtx_ != nullptr; }

private:
    AVBufferRef* deviceCtx_ = nullptr;  // FFmpeg 硬件设备上下文句柄
};
