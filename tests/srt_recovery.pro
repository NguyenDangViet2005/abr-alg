QT += core testlib
QT -= gui
CONFIG += console c++17 testcase
TARGET = tst_srt_recovery
SOURCES += $$PWD/tst_srt_recovery.cpp $$PWD/../srt/SRTAdaptiveBitrateStreaming.cpp $$PWD/../common/IAdaptiveBitrateStreaming.cpp $$PWD/../common/PeerStat.cpp
HEADERS += $$PWD/../srt/SRTAdaptiveBitrateStreaming.h $$PWD/../srt/SRTRecoveryState.h $$PWD/../common/IAdaptiveBitrateStreaming.h
SOURCES += $$PWD/../ABRFactory.cpp $$PWD/../mptcp/XBAdaptiveBitrateStreaming.cpp $$PWD/../mptcp/NetworkReference.cpp
HEADERS += $$PWD/../ABRFactory.h $$PWD/../mptcp/XBAdaptiveBitrateStreaming.h $$PWD/../srt/SRTTuning.h
