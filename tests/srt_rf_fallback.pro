QT += core testlib
QT -= gui
CONFIG += console c++17 testcase
TARGET = tst_srt_rf_fallback
SOURCES += $$PWD/tst_srt_rf_fallback.cpp $$PWD/../srt/SRTAdaptiveBitrateStreaming.cpp $$PWD/../common/IAdaptiveBitrateStreaming.cpp $$PWD/../common/PeerStat.cpp
HEADERS += $$PWD/../srt/SRTAdaptiveBitrateStreaming.h $$PWD/../common/IAdaptiveBitrateStreaming.h
