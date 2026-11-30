#include <QtTest>
#include "../srt/SRTAdaptiveBitrateStreaming.h"
// Engine không còn include kiểu của tầng I/O; test tự lấy struct gốc ở đây.
#include "../dev/RemoteControllerStatus.h"
class RfFallbackTest : public QObject {
    Q_OBJECT
    /// Gửi một mẫu RF qua API ba tham số của engine. Struct gốc do dev/ sở hữu,
    /// engine chỉ nhận isAlive/signal/rssi nên test cũng đi qua đúng cửa đó.
    static void sendRf(SRTAdaptiveBitrateStreaming &abr, const RemoteControllerStatus &s)
    {
        abr.handleRfLinkStatus(s.isAlive, s.signal, s.rssi);
    }
private slots:
    void initialBitrateUsesHealthyQos_data() {
        QTest::addColumn<double>("bandwidthMbps");
        QTest::addColumn<double>("rttMs");
        QTest::addColumn<uint>("expectedKbps");
        QTest::newRow("healthy") << 4.0 << 7.0 << static_cast<uint>(SRTTuning::STARTUP_BITRATE_KBPS);
        QTest::newRow("bandwidth-limited") << 0.7 << 7.0 << 600u;
        QTest::newRow("missing-bandwidth") << 0.0 << 7.0 << 100u;
        QTest::newRow("high-rtt") << 4.0 << 100.0 << 100u;
    }

    void initialBitrateUsesHealthyQos() {
        QFETCH(double, bandwidthMbps);
        QFETCH(double, rttMs);
        QFETCH(uint, expectedKbps);
        SRTAdaptiveBitrateStreaming abr;
        QSignalSpy changes(&abr, &IAdaptiveBitrateStreaming::bitrateChanged);
        abr.start();

        RemoteControllerStatus rf;
        rf.isAlive = true;
        rf.signal = 100;
        rf.rssi = -30;
        sendRf(abr, rf);

        PeerStat peer;
        peer.msRTT = rttMs;
        peer.mbpsBandwidth = bandwidthMbps;
        peer.mbpsSendRate = 0.2;
        peer.pktSentTotal = 100;
        abr.handleQosCameraConnection({peer});

        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.first().at(0).toUInt(), expectedKbps);
    }

    void clearStateRespectsBandwidthCap() {
        SRTAdaptiveBitrateStreaming abr;
        QSignalSpy changes(&abr, &IAdaptiveBitrateStreaming::bitrateChanged);
        abr.setMaxAbrBitrate(400);
        abr.start();

        RemoteControllerStatus rf;
        rf.isAlive = true;
        rf.signal = 100;
        rf.rssi = -30;
        PeerStat peer;
        peer.peerAddress = "192.168.144.30";
        peer.peerPort = 49975;
        peer.msRTT = 7;
        peer.mbpsSendRate = 0.2;

        const auto sample = [&](double bandwidth) {
            QTest::qWait(250);
            sendRf(abr, rf);
            peer.mbpsBandwidth = bandwidth;
            peer.pktSentTotal += 100;
            abr.handleQosCameraConnection({peer});
        };
        const auto bitrate = [&]() {
            return changes.isEmpty() ? 0u : changes.last().at(0).toUInt();
        };

        for (int i = 0; i < 60 && bitrate() < 400; ++i) sample(0.5);
        QCOMPARE(bitrate(), 400u);

        // A lone estimate dip can put the moving average below the cap.
        for (int i = 0; i < 5; ++i) sample(0.5);
        sample(0.2);
        QCOMPARE(bitrate(), 400u);
        sample(0.5);
        QCOMPARE(bitrate(), 400u);

        // RTT and loss stay clean while the sustained bandwidth cap drops.
        for (int i = 0; i < 12; ++i) sample(0.25);
        QCOMPARE(bitrate(), 200u);
        for (int i = 0; i < 10; ++i) sample(0.25);
        QCOMPARE(bitrate(), 200u);
    }

    void strongRfAtStartupAcceleratesWithCleanQos() {
        SRTAdaptiveBitrateStreaming abr;
        QSignalSpy changes(&abr, &IAdaptiveBitrateStreaming::bitrateChanged);
        abr.start();

        RemoteControllerStatus rf;
        rf.isAlive = true;
        rf.signal = 100;
        rf.rssi = -60;
        PeerStat peer;
        peer.msRTT = 7;
        peer.mbpsBandwidth = 5;
        peer.mbpsSendRate = 1.0; // Confirm that the startup target is actually carried.

        for (int i = 0; i < 25 && changes.size() < 2; ++i) {
            sendRf(abr, rf);
            peer.pktSentTotal += 100;
            abr.handleQosCameraConnection({peer});
            if (changes.size() < 2) QTest::qWait(200);
        }
        QCOMPARE(changes.size(), 2);
        QCOMPARE(changes.at(0).at(0).toUInt(), static_cast<uint>(SRTTuning::STARTUP_BITRATE_KBPS));
        QCOMPARE(changes.at(1).at(0).toUInt(),
                 SRTTuning::STARTUP_BITRATE_KBPS + abr.RF_RECOVERY_MAX_STEP_KBPS);
    }

    void sparseCameraQosCanStillIncreaseBitrate() {
        SRTAdaptiveBitrateStreaming abr;
        QSignalSpy changes(&abr, &IAdaptiveBitrateStreaming::bitrateChanged);
        abr.start();

        RemoteControllerStatus rf;
        rf.isAlive = true;
        rf.signal = 100;
        rf.rssi = -50;
        PeerStat peer;
        peer.msRTT = 7;
        peer.mbpsBandwidth = 6;
        peer.mbpsSendRate = 1;

        for (int i = 0; i < 3; ++i) {
            sendRf(abr, rf);
            peer.pktSentTotal += 500;
            abr.handleQosCameraConnection({peer});
            if (i < 2) {
                QTest::qWait(1200);
                sendRf(abr, rf);
                QTest::qWait(1200);
            }
        }
        QCOMPARE(changes.size(), 2);
        // Three sparse samples permit a normal step, but are not enough to
        // finish the five-sample RTT baseline required by fast recovery.
        QCOMPARE(changes.last().at(0).toUInt(), SRTTuning::STARTUP_BITRATE_KBPS + 200u);
    }

    void strongerRfAcceleratesOnlyWithCleanQos_data() {
        QTest::addColumn<double>("bandwidthMbps");
        QTest::addColumn<int>("packetLoss");
        QTest::addColumn<uint>("expectedFirstIncrease");
        QTest::newRow("healthy") << 5.0 << 0 << 1450u;
        QTest::newRow("bandwidth-limited") << 1.0 << 0 << 700u;
        QTest::newRow("isolated-loss-after-rf-recovery") << 5.0 << 1 << 1450u;
        QTest::newRow("burst-loss-after-rf-recovery") << 5.0 << 2 << 450u;
    }

    void strongerRfAcceleratesOnlyWithCleanQos() {
        QFETCH(double, bandwidthMbps);
        QFETCH(int, packetLoss);
        QFETCH(uint, expectedFirstIncrease);
        SRTAdaptiveBitrateStreaming abr;
        QSignalSpy changes(&abr, &IAdaptiveBitrateStreaming::bitrateChanged);
        abr.start();

        RemoteControllerStatus rf;
        rf.isAlive = true;
        rf.signal = 100;
        rf.rssi = -83;
        PeerStat peer;
        peer.msRTT = 7;
        peer.mbpsBandwidth = bandwidthMbps;
        peer.mbpsSendRate = 0.25;

        const auto sample = [&]() {
            sendRf(abr, rf);
            peer.pktSentTotal += 100;
            abr.handleQosCameraConnection({peer});
        };
        for (int i = 0; i < 5; ++i) sample();
        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.last().at(0).toUInt(), 250u);

        rf.rssi = -55;
        for (int i = 0; i < 3; ++i) sendRf(abr, rf);
        QCOMPARE(changes.size(), 1);
        peer.pktSndLossTotal += packetLoss;

        for (int i = 0; i < 28 && changes.size() == 1; ++i) {
            sample();
            if (changes.size() == 1) QTest::qWait(200);
        }
        QVERIFY(changes.size() > 1);
        QCOMPARE(changes.at(1).at(0).toUInt(), expectedFirstIncrease);
    }

    void invalidRfKeepsQosAndWatchdogActive() {
        SRTAdaptiveBitrateStreaming abr;
        QSignalSpy changes(&abr, &IAdaptiveBitrateStreaming::bitrateChanged);
        QSignalSpy priority(&abr, &IAdaptiveBitrateStreaming::c2PriorityChanged);
        abr.start();
        abr.onHeartbeatTimeout();
        QCOMPARE(changes.size(), 0); // No camera QoS: no fabricated startup.
        RemoteControllerStatus rf;
        rf.isAlive = true; rf.signal = 100; rf.rssi = 3;
        sendRf(abr, rf);
        PeerStat p;
        p.peerAddress = "192.168.144.30"; p.peerPort = 49975;
        p.msRTT = 7; p.mbpsBandwidth = 4; p.mbpsSendRate = 0.1;
        p.pktSentTotal = 100;
        abr.handleQosCameraConnection({p});
        QVERIFY(!changes.isEmpty());
        QCOMPARE(changes.last().at(0).toUInt(), 100u);
        p.pktRetransTotal = 500; p.pktSndDropTotal = 100;
        abr.handleC2ConnectionStats({p});
        abr.onHeartbeatTimeout();
        QVERIFY(priority.isEmpty()); // Historical totals must not mean critical C2.
        QTest::qWait(2100);
        rf.rssi = 1; sendRf(abr, rf);
        p.pktSentTotal += 100;
        abr.handleQosCameraConnection({p});
        for (const auto &change : changes) QVERIFY(change.at(0).toUInt() <= 100u);
        QTest::qWait(5100);
        abr.onHeartbeatTimeout();
        QCOMPARE(changes.last().at(0).toUInt(), 100u); // A brief gap holds the target.
        QTest::qWait(static_cast<int>(abr.CAMERA_QOS_FALLBACK_TIMEOUT_MS - abr.CAMERA_QOS_STALE_TIMEOUT_MS));
        abr.onHeartbeatTimeout();
        QCOMPARE(changes.last().at(0).toUInt(), 50u); // Watchdog can reduce without RSSI.
        rf.rssi = -60;
        sendRf(abr, rf);
        p.pktSentTotal += 100;
        abr.handleQosCameraConnection({p});
        abr.onHeartbeatTimeout();
        // Recovery needs fresh baseline samples and a stable clear interval.
        for (int i = 0; i < 40 && changes.last().at(0).toUInt() <= 50u; ++i) {
            QTest::qWait(250);
            sendRf(abr, rf);
            p.pktSentTotal += 100;
            abr.handleQosCameraConnection({p});
        }
        QVERIFY(changes.last().at(0).toUInt() > 50u);
        abr.stop();
    }
};
QTEST_GUILESS_MAIN(RfFallbackTest)
#include "tst_srt_rf_fallback.moc"
