// qtcompat：集中处理 Qt 5 / Qt 6 的 API 差异，让同一份代码在三个环境都能编译——
// Mac（Qt 6，Homebrew）、RK3588 板子（Qt 5.15.8）、Windows（Qt 5.14.2）。
// 差异主要在 QtMultimedia：Qt 6 把 PCM 输出 / 录音 / 设备枚举分别改成 QAudioSink / QAudioSource /
// QAudioDevice + QMediaDevices，QMediaPlayer 的音量和设备改由单独的 QAudioOutput 对象负责
// （注意：Qt 6 的 QAudioOutput 和 Qt 5 的 QAudioOutput 是两个完全不同的类）。
// 业务代码只用这里的别名和函数，不直接写 #if QT_VERSION。
#pragma once
#include <QtGlobal>
#include <QAudioFormat>
#include <QMediaPlayer>
#include <QMouseEvent>
#include <QPoint>
#include <QTextStream>
#include <QUrl>
#include <functional>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#  include <QAudioDevice>
#  include <QAudioOutput>
#  include <QAudioSink>
#  include <QAudioSource>
#  include <QMediaDevices>
#  include <QStringConverter>
using RbAudioSink     = QAudioSink;                   // PCM 输出设备（AudioDecodeThread 写 PCM）
using RbAudioSource   = QAudioSource;                 // PCM 录音设备（AudioMixPanel 录麦克风）
using RbAudioDevice   = QAudioDevice;                 // 音频设备描述
using RbPlaybackState = QMediaPlayer::PlaybackState;  // QMediaPlayer 播放状态
#else
#  include <QAudioDeviceInfo>
#  include <QAudioInput>
#  include <QAudioOutput>
using RbAudioSink     = QAudioOutput;
using RbAudioSource   = QAudioInput;
using RbAudioDevice   = QAudioDeviceInfo;
using RbPlaybackState = QMediaPlayer::State;
#endif

namespace qtcompat {

// 16 bit 有符号小端 PCM 格式（项目里播放和录音统一用这个）
inline QAudioFormat pcmS16(int sampleRate, int channels) {
    QAudioFormat fmt;
    fmt.setSampleRate(sampleRate);
    fmt.setChannelCount(channels);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    fmt.setSampleFormat(QAudioFormat::Int16);
#else
    fmt.setSampleSize(16);
    fmt.setSampleType(QAudioFormat::SignedInt);
    fmt.setByteOrder(QAudioFormat::LittleEndian);
    fmt.setCodec("audio/pcm");
#endif
    return fmt;
}

// 每个采样的位数（Qt 6 没有 sampleSize()，改由 bytesPerSample() 推算）
inline int sampleBits(const QAudioFormat& fmt) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return fmt.bytesPerSample() * 8;
#else
    return fmt.sampleSize();
#endif
}

// 枚举所有录音设备
inline QList<RbAudioDevice> audioInputs() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return QMediaDevices::audioInputs();
#else
    return QAudioDeviceInfo::availableDevices(QAudio::AudioInput);
#endif
}

// 系统默认录音设备
inline RbAudioDevice defaultAudioInput() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return QMediaDevices::defaultAudioInput();
#else
    return QAudioDeviceInfo::defaultInputDevice();
#endif
}

// 设备显示名（Qt 6 叫 description()）
inline QString deviceName(const RbAudioDevice& dev) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return dev.description();
#else
    return dev.deviceName();
#endif
}

// 设备不支持请求的格式时，取一个设备支持的替代格式（Qt 6 没有 nearestFormat，用设备首选格式）
inline QAudioFormat nearestFormat(const RbAudioDevice& dev, const QAudioFormat& wanted) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    Q_UNUSED(wanted);
    return dev.preferredFormat();
#else
    return dev.nearestFormat(wanted);
#endif
}

// 在系统默认输出设备上创建 PCM 输出
inline RbAudioSink* createAudioSink(const QAudioFormat& fmt, QObject* parent = nullptr) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return new QAudioSink(QMediaDevices::defaultAudioOutput(), fmt, parent);
#else
    return new QAudioOutput(fmt, parent);
#endif
}

// 在指定录音设备上创建 PCM 录音
inline RbAudioSource* createAudioSource(const RbAudioDevice& dev, const QAudioFormat& fmt,
                                        QObject* parent = nullptr) {
    return new RbAudioSource(dev, fmt, parent);
}

// 新建 QMediaPlayer 后必须调用：Qt 6 的 QMediaPlayer 不绑定 QAudioOutput 就没有声音（也不报错）
inline void setupPlayer(QMediaPlayer* player) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if (!player->audioOutput())
        player->setAudioOutput(new QAudioOutput(player));
#else
    Q_UNUSED(player);
#endif
}

// 设置播放源（Qt 5 setMedia / Qt 6 setSource）
inline void setPlayerSource(QMediaPlayer* player, const QUrl& url) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    player->setSource(url);
#else
    player->setMedia(url);
#endif
}

// 设置音量，percent 取 0～100（Qt 6 的音量在 QAudioOutput 上，取值 0.0～1.0）
inline void setPlayerVolume(QMediaPlayer* player, int percent) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    setupPlayer(player);
    player->audioOutput()->setVolume(qBound(0, percent, 100) / 100.0f);
#else
    player->setVolume(percent);
#endif
}

// 当前播放状态（StoppedState / PlayingState / PausedState 两个版本同名）
inline RbPlaybackState playbackState(const QMediaPlayer* player) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return player->playbackState();
#else
    return player->state();
#endif
}

// 播放状态变化信号（Qt 5 stateChanged / Qt 6 playbackStateChanged），用法：
//   connect(player, qtcompat::playerStateChangedSignal(), receiver, [](RbPlaybackState s){ ... });
inline auto playerStateChangedSignal() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return &QMediaPlayer::playbackStateChanged;
#else
    return &QMediaPlayer::stateChanged;
#endif
}

// 连接播放出错信号（Qt 5 是重载的 error(Error)，Qt 6 是 errorOccurred(Error, QString)）
inline QMetaObject::Connection connectPlayerError(QMediaPlayer* player, QObject* context,
                                                  std::function<void(QMediaPlayer::Error)> fn) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return QObject::connect(player, &QMediaPlayer::errorOccurred, context,
                            [fn](QMediaPlayer::Error err, const QString&) { fn(err); });
#else
    return QObject::connect(player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error),
                            context, [fn](QMediaPlayer::Error err) { fn(err); });
#endif
}

// 鼠标事件的全局坐标（Qt 6 的 globalPos() 已废弃，改用 globalPosition()）
inline QPoint globalPos(const QMouseEvent* ev) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return ev->globalPosition().toPoint();
#else
    return ev->globalPos();
#endif
}

// QTextStream 按 UTF-8 读写（Qt 6 删了 setCodec，改用 setEncoding）
inline void setUtf8(QTextStream& stream) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    stream.setEncoding(QStringConverter::Utf8);
#else
    stream.setCodec("UTF-8");
#endif
}

} // namespace qtcompat
