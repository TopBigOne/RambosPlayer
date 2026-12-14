#include <QtTest>
#include "avsync.h"

class TstAVSync : public QObject {
    Q_OBJECT

private slots:
    void defaultClockIsNegative() {
        AVSync sync;
        QVERIFY(sync.audioClock() < 0.0);
    }

    void setAndGetClock() {
        AVSync sync;
        sync.setAudioClock(1.234);
        QVERIFY(qAbs(sync.audioClock() - 1.234) < 1e-9);
        sync.setAudioClock(3.75);
        QVERIFY(qAbs(sync.audioClock() - 3.75) < 1e-9);
    }

    void videoDelay_onTime() {
        AVSync sync;
        sync.setAudioClock(1.0);
        // 视频 PTS 与音频时钟相同，延迟应接近 0
        double delay = sync.videoDelay(1.0);
        QVERIFY(delay >= 0.0 && delay < 10.0);
    }

    void videoDelay_videoAhead() {
        AVSync sync;
        sync.setAudioClock(1.0);
        // 视频超前音频 200 ms，应等待约 200 ms
        double delay = sync.videoDelay(1.2);
        QVERIFY(delay >= 150.0 && delay <= 250.0);
    }

    void videoDelay_videoLate() {
        AVSync sync;
        sync.setAudioClock(2.0);
        // 视频落后音频 500 ms，超过丢帧阈值，应返回 0
        double delay = sync.videoDelay(1.5);
        QCOMPARE(delay, 0.0);
    }

    // ---- 外部时钟（无音轨的本地文件，#059）----

    // 开启后处于暂停状态：时钟停在起点，不随挂钟前进
    void externalClock_startsPausedAtStart() {
        AVSync sync;
        sync.enableExternalClock(0.0);
        QTest::qWait(60);
        QVERIFY(qAbs(sync.audioClock() - 0.0) < 1e-9);
    }

    // 运行时按挂钟前进
    void externalClock_advancesWhenRunning() {
        AVSync sync;
        sync.enableExternalClock(1.0);
        sync.setPaused(false);
        sync.framePresented(1.0);
        QTest::qWait(100);
        double c = sync.audioClock();
        QVERIFY2(c > 1.05 && c < 1.4, qPrintable(QString("clock=%1").arg(c)));
    }

    // 暂停后冻结在暂停时刻，恢复后从该值继续走
    void externalClock_pauseFreezesAndResumeContinues() {
        AVSync sync;
        sync.enableExternalClock(0.0);
        sync.setPaused(false);
        sync.framePresented(0.0);
        QTest::qWait(80);
        sync.setPaused(true);
        double frozen = sync.audioClock();
        QTest::qWait(80);
        QVERIFY(qAbs(sync.audioClock() - frozen) < 1e-9);
        sync.setPaused(false);
        QTest::qWait(80);
        QVERIFY(sync.audioClock() > frozen + 0.04);
    }

    // seek（setAudioClock）把时钟设到新位置，运行中会从新位置继续前进——
    // 修复前时钟被设成固定值后不再前进，seek 后画面卡住
    void externalClock_seekResetsBaseAndKeepsRunning() {
        AVSync sync;
        sync.enableExternalClock(0.0);
        sync.setPaused(false);
        sync.setAudioClock(10.0);
        sync.framePresented(10.0);
        QVERIFY(qAbs(sync.audioClock() - 10.0) < 0.02);
        QTest::qWait(100);
        QVERIFY(sync.audioClock() > 10.05);
    }

    // 暂停时 seek：停在新位置不动
    void externalClock_seekWhilePausedStaysAtTarget() {
        AVSync sync;
        sync.enableExternalClock(0.0);
        sync.setAudioClock(7.5);
        QTest::qWait(60);
        QVERIFY(qAbs(sync.audioClock() - 7.5) < 1e-9);
    }

    // 走到文件结尾后停在结尾，不再随挂钟无限累加（修复前进度显示 02:51 / 00:29）
    void externalClock_stopsAtEnd() {
        AVSync sync;
        sync.enableExternalClock(0.0, 0.05);
        sync.setPaused(false);
        sync.framePresented(0.0);
        QTest::qWait(120);
        QVERIFY(qAbs(sync.audioClock() - 0.05) < 1e-9);
    }

    // 停在结尾后往回 seek，从新位置继续走
    void externalClock_seekBackFromEndRunsAgain() {
        AVSync sync;
        sync.enableExternalClock(0.0, 1.0);
        sync.setPaused(false);
        sync.setAudioClock(1.0);
        QVERIFY(qAbs(sync.audioClock() - 1.0) < 1e-9);
        sync.setAudioClock(0.2);
        sync.framePresented(0.2);
        QTest::qWait(80);
        double c = sync.audioClock();
        QVERIFY2(c > 0.25 && c < 1.0, qPrintable(QString("clock=%1").arg(c)));
    }

    // 关闭外部时钟后恢复音频时钟模式（未设置时为负值）
    void externalClock_disableRestoresAudioMode() {
        AVSync sync;
        sync.enableExternalClock(3.0);
        sync.setPaused(false);
        sync.disableExternalClock();
        QVERIFY(sync.audioClock() < 0.0);
        sync.setAudioClock(2.0);
        QTest::qWait(60);
        QVERIFY(qAbs(sync.audioClock() - 2.0) < 1e-9);
    }

    // ---- 外部时钟等首帧显示再走（#060）----
    // 修复前点播放时钟立刻走，8K 首帧 327ms 后才解出来，画面从一开始就落后 0.33~0.4s，
    // 正好贴着 0.4s 丢帧线，稍有波动就连续丢帧

    // 开始播放后、首帧显示前时钟停在起点；首帧显示后才开始走
    void externalClock_waitsForFirstFrame() {
        AVSync sync;
        sync.enableExternalClock(0.0, 30.0);
        sync.setPaused(false);
        QTest::qWait(80);
        QVERIFY(sync.waitingForFrame());
        QVERIFY(qAbs(sync.audioClock() - 0.0) < 1e-9);
        sync.framePresented(0.0);
        QVERIFY(!sync.waitingForFrame());
        QTest::qWait(80);
        QVERIFY(sync.audioClock() > 0.04);
    }

    // 首帧的 PTS 成为时钟基准（首帧 PTS 不一定等于起点）
    void externalClock_firstFrameBecomesBase() {
        AVSync sync;
        sync.enableExternalClock(0.0, 30.0);
        sync.setPaused(false);
        sync.framePresented(0.5);
        double c = sync.audioClock();
        QVERIFY2(c >= 0.5 && c < 0.52, qPrintable(QString("clock=%1").arg(c)));
    }

    // seek 后停在目标位置等新画面，新画面显示后从该帧 PTS 继续走
    void externalClock_seekWaitsForFrame() {
        AVSync sync;
        sync.enableExternalClock(0.0, 30.0);
        sync.setPaused(false);
        sync.framePresented(0.0);
        sync.setAudioClock(10.0);
        QTest::qWait(80);
        QVERIFY(sync.waitingForFrame());
        QVERIFY(qAbs(sync.audioClock() - 10.0) < 1e-9);
        sync.framePresented(9.8);
        QTest::qWait(80);
        double c = sync.audioClock();
        QVERIFY2(c > 9.84 && c < 10.2, qPrintable(QString("clock=%1").arg(c)));
    }

    // 暂停中 seek 后显示了新画面：时钟停在该帧，仍保持暂停
    void externalClock_presentedWhilePausedStaysAtFrame() {
        AVSync sync;
        sync.enableExternalClock(0.0, 30.0);
        sync.setAudioClock(7.5);
        sync.framePresented(7.4);
        QTest::qWait(60);
        QVERIFY(!sync.waitingForFrame());
        QVERIFY(qAbs(sync.audioClock() - 7.4) < 1e-9);
    }

    // 不在等首帧时，后续帧的显示不影响时钟
    void externalClock_framePresentedIgnoredWhenNotWaiting() {
        AVSync sync;
        sync.enableExternalClock(0.0, 30.0);
        sync.setPaused(false);
        sync.framePresented(0.0);
        QTest::qWait(40);
        sync.framePresented(5.0);
        QVERIFY(sync.audioClock() < 1.0);
    }

    // 音频时钟模式下 framePresented 无效，也不会进入等待
    void audioClock_framePresentedHasNoEffect() {
        AVSync sync;
        sync.setAudioClock(2.0);
        sync.framePresented(5.0);
        QVERIFY(!sync.waitingForFrame());
        QVERIFY(qAbs(sync.audioClock() - 2.0) < 1e-9);
    }
};

QTEST_MAIN(TstAVSync)
#include "tst_avsync.moc"
