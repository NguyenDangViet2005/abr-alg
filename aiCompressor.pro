QT += core network

CONFIG += c++17
CONFIG += console

TEMPLATE = app
TARGET = aiCompressor

HEADERS += \
    common/C2BitrateGuard.h \
    common/ABRConfigs.h \
    mptcp/ABRGpsMove.h \
    mptcp/ABRJitter.h \
    mptcp/ABRLossBand.h \
    mptcp/ABRRampStep.h \
    mptcp/ABRScoreCliff.h \
    common/ABRTuning.h \
    ABRFactory.h \
    common/IAdaptiveBitrateStreaming.h \
    mptcp/NetworkReference.h \
    mptcp/RouterInterfaceStat.h \
    srt/SRTAdaptiveBitrateStreaming.h \
    srt/SRTRecoveryState.h \
    srt/SRTTuning.h \
    common/PeerStat.h \
    dev/RemoteControllerStatus.h \
    dev/VideoResolutionAdapter.h \
    mptcp/XBAdaptiveBitrateStreaming.h \
    XBQoSService.h \
    dev/CameraControl.h \
    dev/NetworkHandler.h \
    dev/LogUploader.h \
    dev/QoSDebugProtocol.h \
    dev/QoSDebugSender.h \
    dev/RouterNetworkHandler.h \
    dev/SiyiLinkHandler.h

SOURCES += \
    main.cpp \
    ABRFactory.cpp \
    common/IAdaptiveBitrateStreaming.cpp \
    mptcp/NetworkReference.cpp \
    srt/SRTAdaptiveBitrateStreaming.cpp \
    common/PeerStat.cpp \
    dev/VideoResolutionAdapter.cpp \
    mptcp/XBAdaptiveBitrateStreaming.cpp \
    XBQoSService.cpp \
    dev/CameraControl.cpp \
    dev/NetworkHandler.cpp \
    dev/LogUploader.cpp \
    dev/QoSDebugProtocol.cpp \
    dev/QoSDebugSender.cpp \
    dev/RouterNetworkHandler.cpp \
    dev/SiyiLinkHandler.cpp

# Sau refactor 2026-11-30: cho phép include phẳng khi cần, nhưng ưu tiên đường
# dẫn tương đối tường minh trong code.
INCLUDEPATH += common srt mptcp
