#include <QtTest>
#include "../srt/SRTAdaptiveBitrateStreaming.h"
// Engine không còn include kiểu của tầng I/O; test tự lấy struct gốc ở đây.
#include "../dev/RemoteControllerStatus.h"
#include "../ABRFactory.h"

class SrtRecoveryTest : public QObject
{
    Q_OBJECT
    static qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

    static RemoteControllerStatus rf()
    {
        RemoteControllerStatus s;
        s.isAlive = true;
        s.signal = 100;
        s.rssi = -50;
        return s;
    }

    /// Gửi một mẫu RF qua API ba tham số. rf() trả struct mới mỗi lần gọi, nên
    /// tách ra một biến thay vì gọi ba lần trong cùng biểu thức.
    static void sendRf(SRTAdaptiveBitrateStreaming &abr, const RemoteControllerStatus &s)
    {
        abr.handleRfLinkStatus(s.isAlive, s.signal, s.rssi);
    }
    static void sendRf(SRTAdaptiveBitrateStreaming &abr) { sendRf(abr, rf()); }

    static PeerStat prepare(SRTAdaptiveBitrateStreaming &abr, double initialBandwidth = 5.0)
    {
        abr.start();
        abr.m_heartbeatTimer->stop();
        sendRf(abr);
        PeerStat peer;
        peer.peerAddress = "camera";
        peer.peerPort = 1234;
        peer.msRTT = 7;
        peer.mbpsBandwidth = initialBandwidth;
        peer.mbpsSendRate = 1;
        peer.pktSentTotal = 100;
        abr.handleQosCameraConnection({peer});
        // Seed a completed baseline; exercise real QoS decisions without sleeps.
        abr.m_rttMinSeeded = true;
        abr.m_hasLastSent = true;
        abr.m_lastSentTotal = peer.pktSentTotal;
        abr.m_recovery = SRTRecoveryState();
        ready(abr);
        return peer;
    }

    static void ready(SRTAdaptiveBitrateStreaming &abr)
    {
        abr.m_lastBitrateIncrTime = now() - 2100;
        abr.m_lastBitrateChangeTime = now() - 2100;
        abr.m_clearSinceMs = now() - 10000;
        abr.m_cooldownUntilMs = 0;
    }

    static void sample(SRTAdaptiveBitrateStreaming &abr, PeerStat &peer)
    {
        peer.pktSentTotal += 100;
        abr.handleQosCameraConnection({peer});
    }

private slots:
    void changedCameraPeerRejectsWarmupPeaks()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr, 6.91);
        ++peer.peerPort;
        auto check = [&](double raw, double expected) {
            peer.mbpsBandwidth = raw;
            abr.m_lastQosPacketTime = now() - 1000;
            sample(abr, peer);
            QCOMPARE(abr.m_latestSmoothedBw, expected);
        };
        // First five camera reports from port 56806 in the field capture.
        for (double raw : {10.25, 10.91, 10.38, 9.34, 8.24}) {
            check(raw, 6.91);
            abr.m_cameraBandwidthHoldUntilMs -= 1000;
        }
        check(7.48, 7.41);
        check(7.24, 7.24);

        ++peer.peerPort;
        check(4.0, 6.74);
        check(12.0, 6.74);
        abr.m_cameraBandwidthHoldUntilMs = now();
        check(12.0, 7.24);
        check(12.0, 7.74);
        check(12.0, 9.74);
    }

    void sustainedCameraBandwidthStepsWithoutSerial()
    {
        SRTAdaptiveBitrateStreaming abr;
        abr.setSerialConnected(false);
        auto peer = prepare(abr, 6.0);
        auto check = [&](double measured, double expected) {
            peer.mbpsBandwidth = measured;
            abr.m_lastQosPacketTime = now() - 1000;
            sample(abr, peer);
            QCOMPARE(abr.m_latestSmoothedBw, expected);
        };
        check(11, 6.5);
        check(11, 7);
        check(11, 9);
        check(11, 11);
        check(6, 10.5);
        check(6, 10);
        check(6, 8);
        check(6, 6);
    }

    void cameraBandwidthSpikeWithoutSerial()
    {
        SRTAdaptiveBitrateStreaming abr;
        abr.setSerialConnected(false);
        auto peer = prepare(abr, 6.0);
        for (double rawBw : {11.0, 6.0, 2.0, 2.0}) {
            peer.mbpsBandwidth = rawBw;
            abr.m_lastQosPacketTime = now() - 1000;
            const double previous = abr.m_latestSmoothedBw;
            sample(abr, peer);
            QCOMPARE(abr.m_latestSmoothedBw, previous + (rawBw > previous ? 0.5 : -0.5));
        }
        QCOMPARE(abr.m_latestSmoothedBw, 5.0);
    }

    void bandwidthRampsBothWaysAcrossTelemetryRefresh()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr, 2.0);
        abr.m_needRecoveryRefresh = true;
        peer.mbpsBandwidth = 12.0;
        abr.m_lastQosPacketTime = now() - 3000;
        sample(abr, peer);
        QCOMPARE(abr.m_latestSmoothedBw, 2.5);
        peer.mbpsBandwidth = 1.0;
        abr.m_lastQosPacketTime = now() - 1000;
        sample(abr, peer);
        QCOMPARE(abr.m_latestSmoothedBw, 2.0);
    }

    void risingRttWithLossReducesBeforeDebounceExpires()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_rfRecoveryRampActive = false;
        abr.m_previousRawRecoveryRtt = 10;
        abr.m_hasLastLoss = true;
        abr.m_lastLossTotal = 0;
        peer.msRTT = 20;
        peer.pktSndLossTotal = 3;
        sample(abr, peer);
        const auto before = abr.currentBitrate();
        abr.m_congestionStartTimeMs = now();
        peer.msRTT = 30;
        peer.pktSndLossTotal += 3;
        sample(abr, peer);
        QVERIFY(abr.currentBitrate() < before);
    }

    void stalledStreamNeedsRepeatedRetransmissions()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        QSignalSpy restarts(&abr, &IAdaptiveBitrateStreaming::requestKeyframe);
        abr.m_hasLastRetrans = true;
        abr.m_lastRetransTotal = peer.pktRetransTotal;
        peer.mbpsSendRate = 0;
        ++peer.pktRetransTotal;
        abr.handleQosCameraConnection({peer});
        QCOMPARE(restarts.count(), 0);
        QVERIFY(abr.m_stalledSinceMs > 0);
        abr.m_stalledSinceMs = now() - 3100;
        ++peer.pktRetransTotal;
        abr.handleQosCameraConnection({peer});
        QCOMPARE(restarts.count(), 1);
        ++peer.pktRetransTotal;
        abr.handleQosCameraConnection({peer});
        QCOMPARE(restarts.count(), 1);
    }

    void telemetryRecoveryDoesNotRestartVideo()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        QSignalSpy restarts(&abr, &IAdaptiveBitrateStreaming::requestKeyframe);
        abr.m_lastQosPacketTime = now() - 3000;
        sample(abr, peer);
        QCOMPARE(restarts.count(), 0);
    }

    void keepAliveDoesNotStartIncreaseEvaluation()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_cameraQosRecoverySamplesRemaining = 0;
        abr.handleCameraReportedBitrate(1000, 1000);
        abr.handleCameraReportedBitrate(1050, 1000);
        QCOMPARE(abr.m_appliedIncreaseSince, 0);
        abr.handleCameraReportedBitrate(1500, 1500);
        QVERIFY(abr.m_appliedIncreaseSince > 0);
        QCOMPARE(abr.m_appliedPreviousKbps, 1050u);
        const auto appliedAt = abr.m_appliedIncreaseSince;
        abr.handleCameraReportedBitrate(1500, 1500);
        QCOMPARE(abr.m_appliedIncreaseSince, appliedAt);
    }

    void recoveryGapPreservesRecentlyProvenCapacity()
    {
        SRTRecoveryState memory;
        memory.observe(1000, 4000, 4000, true);
        memory.observe(3000, 4000, 4000, true);
        memory.bitrateChanged(4000, 4000, 4500);
        memory.clearPending();
        QVERIFY(!memory.awaitingFeedback());
        QCOMPARE(memory.provenTarget(5000), 4000u);
        QCOMPARE(memory.provenTarget(40000), 0u);
    }

    void outageDoesNotBecomeCapacityCeiling()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.handleCameraReportedBitrate(1000);
        abr.m_previousStableBitrate = 800;
        abr.m_congestionStartTimeMs = now() - 10000;
        abr.m_hasLastLoss = true;
        abr.m_lastLossTotal = peer.pktSndLossTotal;
        peer.pktSndLossTotal += 80;
        sample(abr, peer);
        QCOMPARE(abr.m_lastCongestedBitrate, 0u);
        QVERIFY(abr.currentBitrate() <= 1000u);
    }

    void observationDoesNotLearnCeilingAndToggleClearsMemory()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.setCameraControlEnabled(false);
        abr.m_lastCongestedBitrate = 1300;
        abr.setCameraControlEnabled(true);
        QCOMPARE(abr.m_lastCongestedBitrate, 0u);
        abr.setCameraControlEnabled(false);
        abr.applyNewBitrate(1500, 7, 5, 0);
        QVERIFY(!abr.m_recovery.awaitingFeedback());
        abr.m_previousStableBitrate = 1000;
        abr.m_congestionStartTimeMs = now() - 10000;
        peer.pktSndLossTotal += 20;
        sample(abr, peer);
        QCOMPARE(abr.m_lastCongestedBitrate, 0u);
    }


    void reportedCeilingTracksDecisionLimits()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        // Strong RF must not hide the bandwidth cap computed by real QoS processing.
        abr.m_latestSmoothedBw = 1.0;
        peer.mbpsBandwidth = 1.0;
        sample(abr, peer);
        const auto bandwidthCap = abr.calculateNetworkPartitionCeiling(
            1.0, 0.0, SRTAdaptiveBitrateStreaming::CongestionState::Clear);
        QCOMPARE(abr.effectiveAbrCeiling(6000), bandwidthCap);
        QVERIFY(bandwidthCap < 6000u);
        abr.m_lastCongestedBitrate = 400;
        QCOMPARE(abr.effectiveAbrCeiling(6000), 400u);
        // A bounded probe raises the learned ceiling; rollback restores it immediately.
        abr.m_lastCongestedBitrate = 450;
        QCOMPARE(abr.effectiveAbrCeiling(6000), 450u);
        abr.m_lastCongestedBitrate = 400;
        QCOMPARE(abr.effectiveAbrCeiling(6000), 400u);
        QCOMPARE(abr.effectiveAbrCeiling(50), 50u);
        abr.reset(0);
        QCOMPARE(abr.m_bandwidthCapKbps, abr.m_maxBitrateKbps);
    }

    void factoryUsesSrtCeiling()
    {
        ABRFactory factory;
        factory.startCameraSocketAbr();
        QVERIFY(factory.srtAbr());
        QCOMPARE(factory.srtAbr()->m_maxBitrateKbps, 6000u);
        QCOMPARE(factory.srtAbr()->m_c2RateTracker.ceiling, 6000);
        factory.stopCameraSocketAbr();
    }

    void srtCeilingIsIndependentAndRespectsUltraRfCap()
    {
        QCOMPARE(static_cast<unsigned int>(ABR_DEFAULT_MAX_ABR_BITRATE), 4000u);
        QCOMPARE(SRTTuning::DEFAULT_MAX_BITRATE_KBPS, 6000u);
        QCOMPARE(RF_ENVIRONMENTS[0].ceilingKbps, 5000u);
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        QCOMPARE(abr.currentBitrate(), 1000u);
        QCOMPARE(abr.m_c2RateTracker.ceiling, 6000);
        abr.m_currentBitrateKbps = 4000;
        abr.m_latestSmoothedBw = 8.0;
        peer.mbpsBandwidth = 8.0;
        for (int i = 0; i < 6; ++i) {
            const unsigned int current = abr.currentBitrate();
            peer.mbpsSendRate = current / 1000.0;
            if (abr.m_recovery.awaitingFeedback())
                abr.m_recovery.bitrateChanged(now() - 1000,
                    abr.m_recovery.rollbackTarget(), current);
            ready(abr);
            sample(abr, peer);
            QVERIFY(abr.currentBitrate() <= 5000u);
            if (i == 0) QVERIFY(abr.currentBitrate() > 4000u);
        }
        QCOMPARE(abr.currentBitrate(), 5000u);
        abr.setSerialConnected(false);
        QCOMPARE(abr.m_c2RateTracker.ceiling, 6000);
        abr.reset(0);
        QCOMPARE(abr.currentBitrate(), 1000u);
    }

    void recoveryStepTapersAndClamps()
    {
        QCOMPARE(SRTRecoveryState::step(1000, 3000), 800u);
        QCOMPARE(SRTRecoveryState::step(1800, 3000), 600u);
        QCOMPARE(SRTRecoveryState::step(2400, 3000), 300u);
        QCOMPARE(SRTRecoveryState::step(2700, 3000), 200u);
        QCOMPARE(SRTRecoveryState::step(2900, 3000), 100u);
        QCOMPARE(SRTRecoveryState::step(3000, 3000), 0u);
        QCOMPARE(SRTRecoveryState::step(3000, 1000), 0u);
    }

    void memoryNeedsSustainedActualTrafficAndExpires()
    {
        SRTRecoveryState memory;
        memory.observe(1000, 3000, 1000, true);
        memory.observe(5000, 3000, 1000, true);
        QCOMPARE(memory.provenTarget(5000), 0u);
        memory.observe(6000, 3000, 3000, true);
        memory.observe(7000, 3000, 3000, false);
        memory.observe(8000, 3000, 3000, true);
        memory.observe(9000, 3000, 3000, true);
        QCOMPARE(memory.provenTarget(9000), 0u);
        memory.observe(9500, 3000, 3000, true);
        QCOMPARE(memory.provenTarget(9500), 3000u);
        memory.bitrateChanged(10000, 3000, 1000);
        memory.observe(11000, 1000, 1000, true);
        memory.observe(13000, 1000, 1000, true);
        QCOMPARE(memory.provenTarget(13000), 3000u);
        QCOMPARE(memory.provenTarget(39501), 0u);
    }

    void pendingStepNeedsNewFeedbackAtTarget()
    {
        SRTRecoveryState memory;
        memory.bitrateChanged(1000, 1000, 1800);
        memory.observe(1000, 1800, 1800, true);
        QVERIFY(memory.awaitingFeedback());
        memory.observe(2000, 1800, 1000, true);
        QVERIFY(memory.awaitingFeedback());
        QCOMPARE(memory.rollbackTarget(), 1000u);
        memory.observe(3000, 1800, 1800, false);
        QVERIFY(memory.awaitingFeedback());
        memory.observe(4000, 1800, 1800, true);
        QVERIFY(!memory.awaitingFeedback());
        memory.bitrateChanged(5000, 1800, 1900);
        memory.observe(6000, 1900, 1800, true);
        QVERIFY(memory.awaitingFeedback()); // Old load cannot confirm a small probe.
        memory.observe(7000, 1900, 1900, true);
        QVERIFY(!memory.awaitingFeedback());
    }

    void fastRampWaitsForActualFreshFeedback()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1800u);
        ready(abr);
        abr.handleQosCameraConnection({peer}); // Repeated counters.
        QCOMPARE(abr.currentBitrate(), 1800u);
        sample(abr, peer); // New counters, but encoder still at 1000.
        QCOMPARE(abr.currentBitrate(), 1800u);
        abr.m_recovery.bitrateChanged(now() - 1000, 1000, 1800);
        peer.mbpsSendRate = 1.8;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 2600u);
    }

    void recoveringWithinSameRfRegionUsesProvenRate()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_rfRecoveryRampActive = false;
        abr.m_recovery.observe(now() - 3000, 3000, 3000, true);
        abr.m_recovery.observe(now() - 1000, 3000, 3000, true);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1800u);
    }

    void recoveryHonorsLearnedAndBandwidthCaps()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastCongestedBitrate = 1300;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1200u); // Taper toward 1300.
        SRTAdaptiveBitrateStreaming limited;
        auto limitedPeer = prepare(limited);
        limitedPeer.mbpsBandwidth = 1.5;
        sample(limited, limitedPeer);
        QVERIFY(limited.currentBitrate() <= 1350u); // Raw estimate caps recovery.
        SRTAdaptiveBitrateStreaming dipped;
        auto dippedPeer = prepare(dipped);
        dippedPeer.mbpsBandwidth = 1.0; // Raw cap below current; average still high.
        sample(dipped, dippedPeer);
        QCOMPARE(dipped.currentBitrate(), 1000u);
    }

    void rawRttRiseBlocksIncreaseBeforeMedianCatchesUp()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_previousRawRecoveryRtt = 7;
        peer.msRTT = 16;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1000u);
    }

    void lowRawRttRiseStillAllowsIncrease()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_rttMin = 5.0;
        abr.m_previousRawRecoveryRtt = 7.0;
        peer.msRTT = 13.68;
        sample(abr, peer);
        QVERIFY(abr.currentBitrate() > 1000u);
        QCOMPARE(abr.m_lastCongestedBitrate, 0u);
    }

    void unconfirmedIncreaseToleratesIsolatedLossAndRollsBackOnRepeatedLoss()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1800u);
        ++peer.pktSndLossTotal;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1800u);
        QVERIFY(abr.m_recovery.awaitingFeedback());
        QVERIFY(abr.m_rfRecoveryRampActive);
        abr.handleQosCameraConnection({peer}); // Duplicate does not clear the loss streak.
        ++peer.pktSndLossTotal;
        sample(abr, peer);
        QVERIFY(abr.currentBitrate() <= 1000u);
        QVERIFY(!abr.m_rfRecoveryRampActive);
    }

    void degradedC2DisablesFastRecovery()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_c2Priority = SRTAdaptiveBitrateStreaming::C2PriorityLevel::High;
        sample(abr, peer);
        QVERIFY(abr.currentBitrate() <= 1200u);
    }

    void recoveryAndProbeRespectC2Ceiling()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_c2RateTracker.ceiling = 1300;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1200u);
        SRTAdaptiveBitrateStreaming probing;
        auto probePeer = prepare(probing);
        probing.m_c2RateTracker.ceiling = 1000;
        probing.m_lastCongestedBitrate = 1000;
        probing.m_probeHealthySince = now() - 6000;
        probing.m_lastProbeTime = now() - 6000;
        sample(probing, probePeer);
        QCOMPARE(probing.currentBitrate(), 1000u);
        QCOMPARE(probing.m_probePreviousCeiling, 0u);
    }

    void restoredC2StartsFastRecoveryAfterCameraWarmupInStrongRf()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        auto strongRf = rf();
        strongRf.rssi = -65;
        for (int i = 0; i < 5; ++i) sendRf(abr, strongRf);
        QCOMPARE(abr.m_currentEnvCeiling, 3000u);
        abr.setSerialConnected(true);
        const auto nowMs = abr.m_c2RateClock.elapsed();
        abr.m_c2RateTracker.receive({{"control:1235", 8, 0, 0}},
                                    nowMs - C2BitrateGuard::outageMs - 1, 1000);
        abr.onHeartbeatTimeout();
        QCOMPARE(abr.currentBitrate(), 250u);
        QCOMPARE(abr.effectiveAbrCeiling(6000), 250u);

        PeerStat c2;
        c2.peerAddress = "control";
        c2.peerPort = 1235;
        c2.msRTT = 8;
        abr.handleC2ConnectionStats({c2});
        QVERIFY(abr.m_c2RecoveryRampPending);
        abr.m_cameraQosRecoverySamplesRemaining = SRTTuning::CAMERA_QOS_RECOVERY_SAMPLES;
        abr.m_clearSinceMs = 0;
        abr.handleQosCameraConnection({peer});
        QCOMPARE(abr.m_cameraQosRecoverySamplesRemaining, SRTTuning::CAMERA_QOS_RECOVERY_SAMPLES);
        peer.mbpsSendRate = 0.25;
        sample(abr, peer);
        QVERIFY(abr.m_clearSinceMs > 0);
        const auto clearSince = now() - 2000;
        abr.m_clearSinceMs = clearSince;
        for (int i = 1; i < SRTTuning::CAMERA_QOS_RECOVERY_SAMPLES; ++i) sample(abr, peer);
        QCOMPARE(abr.m_cameraQosRecoverySamplesRemaining, 0);
        QCOMPARE(abr.m_clearSinceMs, clearSince);
        abr.m_lastBitrateIncrTime = now() - 2100;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 250u);
        QVERIFY(abr.m_c2RecoveryRampPending);

        QTest::qWait(20); // Give the next report a distinct monotonic timestamp.
        abr.handleC2ConnectionStats({c2});
        QCOMPARE(abr.m_c2RateTracker.ceiling, 1450);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1150u);
        QVERIFY(abr.m_recovery.awaitingFeedback());
        QVERIFY(!abr.m_c2RecoveryRampPending);

        QTest::qWait(1000);
        abr.handleC2ConnectionStats({c2});
        QCOMPARE(abr.m_c2RateTracker.ceiling, 2650);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1150u);
        peer.mbpsSendRate = 1.15;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 2250u);
    }

    void restoredRfCanProbeLearnedCeilingBeforeNormalRetention()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastCongestedBitrate = 1000;
        abr.handleSiyiLinkLost();
        sendRf(abr);
        sample(abr, peer);
        QVERIFY(abr.m_rfRecoveryRampActive);
        QCOMPARE(abr.m_lastCongestedBitrate, 1000u);

        ready(abr);
        abr.m_rttMinSeeded = true;
        abr.m_probeHealthySince = now() - 2000;
        abr.m_lastProbeTime = now() - 2000;
        sample(abr, peer);
        QCOMPARE(abr.m_probePreviousCeiling, 1000u);
        QCOMPARE(abr.currentBitrate(), 1400u);
    }

    void probeLiftsOnlyOneStepThenRollsBackAndBacksOff()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastCongestedBitrate = 1000;
        abr.m_probeHealthySince = now() - 6000;
        abr.m_lastProbeTime = now() - 6000;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1400u);
        QCOMPARE(abr.m_probePreviousCeiling, 1000u);
        QCOMPARE(abr.m_lastCongestedBitrate, 1400u);
        ++peer.pktSndDropTotal;
        sample(abr, peer);
        QVERIFY(abr.currentBitrate() <= 1000u);
        QCOMPARE(abr.m_lastCongestedBitrate, 1000u);
        QCOMPARE(abr.m_probeRetryDelayMs, 10000);
        QCOMPARE(abr.m_probePreviousCeiling, 0u);
    }

    void probeCanStartAndConfirmWithIntermittentLightLoss()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_hasLastLoss = true;
        abr.m_lastLossTotal = peer.pktSndLossTotal;
        abr.m_lastCongestedBitrate = 1000;
        const auto healthySince = now() - 6000;
        abr.m_probeHealthySince = healthySince;
        abr.m_lastProbeTime = now() - 6000;
        ++peer.pktSndLossTotal;
        sample(abr, peer);
        QVERIFY(abr.m_lossPercentAvg > 0.0);
        QCOMPARE(abr.currentBitrate(), 1000u);
        QCOMPARE(abr.m_probeHealthySince, healthySince);

        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1400u);
        QCOMPARE(abr.m_probePreviousCeiling, 1000u);

        abr.m_recovery.bitrateChanged(now() - 3000, 1000, 1400);
        ready(abr);
        peer.mbpsSendRate = 1.4;
        sample(abr, peer);
        const auto startedAt = now() - 2100;
        abr.m_probeStartedAt = startedAt;
        ++peer.pktSndLossTotal;
        sample(abr, peer);
        abr.handleQosCameraConnection({peer});
        QCOMPARE(abr.currentBitrate(), 1400u);
        QCOMPARE(abr.m_probePreviousCeiling, 1000u);
        QCOMPARE(abr.m_probeStartedAt, startedAt);

        sample(abr, peer);
        QCOMPARE(abr.m_probePreviousCeiling, 0u);
        QCOMPARE(abr.m_lastCongestedBitrate, 1400u);
    }

    void rttCancelledProbeWaitsAndRetriesWithSmallerStep()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_currentBitrateKbps = 3800;
        abr.m_lastCongestedBitrate = 3800;
        abr.m_rfRecoveryRampActive = false;
        peer.mbpsBandwidth = 7;
        peer.mbpsSendRate = 4;
        abr.m_probeHealthySince = now() - 6000;
        abr.m_lastProbeTime = now() - 6000;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 4200u);

        abr.m_rttMin = 10;
        abr.m_previousRawRecoveryRtt = 13;
        peer.msRTT = 17;
        peer.mbpsSendRate = 4.4;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 3800u);
        QCOMPARE(abr.m_probeRetryDelayMs, 10000);

        peer.msRTT = 7;
        peer.mbpsSendRate = 4;
        ready(abr);
        abr.m_probeHealthySince = now() - 6000;
        abr.m_lastProbeTime = now() - 6000;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 3800u);

        abr.m_lastProbeTime = now() - 11000;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 4000u);
    }

    void probeConfirmsOnlyAfterCarryingNewRate()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastCongestedBitrate = 1000;
        abr.m_probeHealthySince = now() - 6000;
        abr.m_lastProbeTime = now() - 6000;
        sample(abr, peer);
        abr.m_recovery.bitrateChanged(now() - 3000, 1000, 1400);
        abr.m_probeStartedAt = now() - 3000;
        ready(abr);
        peer.mbpsSendRate = 0.5;
        sample(abr, peer);
        QCOMPARE(abr.m_probePreviousCeiling, 1000u);
        peer.mbpsSendRate = 1.4;
        sample(abr, peer);
        QCOMPARE(abr.m_probePreviousCeiling, 1000u);
        // Only time spent actually carrying the probe counts as confirmation.
        abr.m_probeStartedAt = now() - 2100;
        sample(abr, peer);
        QCOMPARE(abr.m_probePreviousCeiling, 0u);
        QCOMPARE(abr.m_lastCongestedBitrate, 1400u);
    }

    void resetAndPeerChangeInvalidateRecoveryMemory()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_recovery.observe(now() - 3000, 3000, 3000, true);
        abr.m_recovery.observe(now() - 1000, 3000, 3000, true);
        peer.peerAddress = "new-camera";
        sample(abr, peer);
        QCOMPARE(abr.m_recovery.provenTarget(now()), 0u);
        QVERIFY(!abr.m_rfRecoveryRampActive);
        abr.reset(1000);
        QCOMPARE(abr.m_recovery.provenTarget(now()), 0u);
        QVERIFY(!abr.m_recovery.awaitingFeedback());
    }

    void counterResetInvalidatesMemoryAndBlocksIncrease()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_recovery.observe(now() - 3000, 3000, 3000, true);
        abr.m_recovery.observe(now() - 1000, 3000, 3000, true);
        peer.pktSentTotal = 1;
        abr.handleQosCameraConnection({peer});
        QCOMPARE(abr.m_recovery.provenTarget(now()), 0u);
        QCOMPARE(abr.currentBitrate(), 1000u);
        QVERIFY(!abr.m_rfRecoveryRampActive);
    }

    void recoveryRequiresDecisionInterval()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastBitrateIncrTime = now() - 100;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1000u);
        abr.m_lastBitrateIncrTime = now() - 1100;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1800u);
        SRTAdaptiveBitrateStreaming nearCap;
        auto nearPeer = prepare(nearCap);
        nearCap.m_lastCongestedBitrate = 1150;
        nearCap.m_lastBitrateIncrTime = now() - 1100;
        sample(nearCap, nearPeer);
        QCOMPARE(nearCap.currentBitrate(), 1000u); // Near target keeps 2 s cadence.
    }

    void probeRoundsTargetAndCanConfirmAtAppliedBitrate()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastCongestedBitrate = 250;
        abr.m_currentBitrateKbps = 250;
        abr.m_probeHealthySince = now() - 6000;
        abr.m_lastProbeTime = now() - 6000;
        peer.mbpsSendRate = 0.25;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 350u);
        QCOMPARE(abr.m_lastCongestedBitrate, 350u);
        QCOMPARE(abr.m_probePreviousCeiling, 250u);
        peer.mbpsSendRate = 0.35;
        abr.m_recovery.bitrateChanged(now() - 3000, 250, 350);
        abr.m_probeStartedAt = now() - 2100;
        ready(abr);
        sample(abr, peer);
        QCOMPARE(abr.m_probePreviousCeiling, 0u);
        QCOMPARE(abr.m_lastCongestedBitrate, 350u);
    }

    void learnedCeilingRequiresIncreasedLoadAndRoundsDown_data()
    {
        QTest::addColumn<int>("failures");
        QTest::addColumn<unsigned int>("learnedCeiling");
        QTest::newRow("isolated-loss") << 1 << 0u;
        QTest::newRow("multiple-failures") << 2 << 1250u;
    }

    void learnedCeilingRequiresIncreasedLoadAndRoundsDown()
    {
        QFETCH(int, failures);
        QFETCH(unsigned int, learnedCeiling);
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_cameraQosRecoverySamplesRemaining = 0;
        abr.m_hasLastLoss = true;
        abr.m_lastLossTotal = peer.pktSndLossTotal;
        abr.handleCameraReportedBitrate(1275, 1250);
        abr.handleCameraReportedBitrate(1500, 1500);
        QVERIFY(abr.m_appliedIncreaseSince > 0);
        abr.m_currentBitrateKbps = 1500;
        abr.m_lastBitrateIncrTime = now();

        peer.mbpsSendRate = 1.275;
        ++peer.pktSndLossTotal;
        sample(abr, peer);
        QCOMPARE(abr.m_lastCongestedBitrate, 0u);

        sample(abr, peer); // Separate the first loss from the loaded sample.
        peer.mbpsSendRate = 1.5;
        peer.pktSndLossTotal += failures;
        sample(abr, peer);
        QCOMPARE(abr.m_lastCongestedBitrate, learnedCeiling);
        QCOMPARE(abr.currentBitrate(), learnedCeiling > 0 ? learnedCeiling : 1500u);
    }

    void cleanLowLoadTimesOutWithoutLearningCeiling()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_currentBitrateKbps = 1500;
        abr.m_recovery.bitrateChanged(now() - SRTTuning::RECOVERY_FEEDBACK_TIMEOUT_MS, 1000, 1500);
        peer.mbpsSendRate = 1.0;
        sample(abr, peer);
        QVERIFY(!abr.m_recovery.awaitingFeedback());
        QCOMPARE(abr.currentBitrate(), 1500u);
        QCOMPARE(abr.m_lastCongestedBitrate, 0u);
        ready(abr);
        sample(abr, peer);
        QVERIFY(abr.currentBitrate() > 1500u);
    }

    void unloadedProbeExpiresAndRestoresPreviousCeiling()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_currentBitrateKbps = 1500;
        abr.m_lastCongestedBitrate = 1500;
        abr.m_probePreviousCeiling = 1000;
        abr.m_lastProbeTime = now() - SRTTuning::FAILURE_MEMORY_PROBE_TIMEOUT_MS;
        abr.m_recovery.bitrateChanged(abr.m_lastProbeTime, 1000, 1500);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1000u);
        QCOMPARE(abr.m_lastCongestedBitrate, 1000u);
        QCOMPARE(abr.m_probePreviousCeiling, 0u);
        QCOMPARE(abr.m_probeRetryDelayMs, SRTTuning::FAILURE_MEMORY_PROBE_INTERVAL_MS);
    }

    void consecutiveRfUpgradesKeepFeedbackAndRampToCeiling()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr, 8.0);
        auto weaker = rf();
        weaker.rssi = -70;
        for (int i = 0; i < 5; ++i) sendRf(abr, weaker);
        QCOMPARE(abr.m_currentEnvCeiling, 2000u);
        auto strong = rf();
        strong.rssi = -65;
        for (int i = 0; i < 5; ++i) sendRf(abr, strong);
        QCOMPARE(abr.m_currentEnvCeiling, 3000u);
        ready(abr);
        peer.mbpsBandwidth = 8.0;
        QCOMPARE(abr.currentBitrate(), 1000u);
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 2200u);
        QVERIFY(abr.m_recovery.awaitingFeedback());

        ready(abr);
        for (int i = 0; i < 3; ++i) sendRf(abr);
        QCOMPARE(abr.m_currentEnvCeiling, 5000u);
        QVERIFY(abr.m_recovery.awaitingFeedback());
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 2200u);

        unsigned int previous = 1000u;
        for (const unsigned int target : {3400u, 4600u, 5000u}) {
            const auto current = abr.currentBitrate();
            abr.m_recovery.bitrateChanged(now() - 600, previous, current);
            abr.m_lastBitrateIncrTime = now() - SRTTuning::RF_RECOVERY_INTERVAL_MS;
            peer.mbpsSendRate = current / 1000.0;
            sample(abr, peer);
            QCOMPARE(abr.currentBitrate(), target);
            previous = current;
        }
    }

    void probeRequiresContinuousHealthAndHonorsBackoff()
    {
        SRTAdaptiveBitrateStreaming abr;
        auto peer = prepare(abr);
        abr.m_lastCongestedBitrate = 1000;
        abr.m_probeHealthySince = now() - 6000;
        abr.m_lastProbeTime = now() - 6000;
        abr.m_probeRetryDelayMs = 10000;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1000u);
        const auto lastProbeTime = now() - 11000;
        abr.m_lastProbeTime = lastProbeTime;
        abr.m_previousRawRecoveryRtt = 7;
        peer.msRTT = 16;
        sample(abr, peer);
        QCOMPARE(abr.m_probeHealthySince, 0);
        QCOMPARE(abr.m_lastProbeTime, lastProbeTime);
        QCOMPARE(abr.currentBitrate(), 1000u);
        peer.msRTT = 7;
        sample(abr, peer);
        QCOMPARE(abr.currentBitrate(), 1000u);
        QCOMPARE(abr.m_probePreviousCeiling, 0u);
    }
};

QTEST_GUILESS_MAIN(SrtRecoveryTest)
#include "tst_srt_recovery.moc"
