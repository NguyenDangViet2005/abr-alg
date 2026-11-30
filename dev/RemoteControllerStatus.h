#ifndef REMOTECONTROLLERSTATUS_H
#define REMOTECONTROLLERSTATUS_H

#include <QtGlobal>

// Trạng thái link RF của tay điều khiển. 12 field, đơn vị như kernel/SIYI trả về.
//
// Đổi tên từ RemoteControllerStatus (2026-11-30) để hai repo xbfirm và XBQoSService dùng
// chung một tên: xbfirm/settings/GeneralConfigs.h đã có struct y hệt tên
// RemoteControllerStatus, nên SRTAdaptiveBitrateStreaming chỉ cần một #ifdef ở
// chỗ include thay vì phải có hai kiểu song song.
struct RemoteControllerStatus {
    uint16_t sequence = 0;
    int signal = 0;         // 0 - 100%
    int inactiveTime = 0;   // ms
    int upstream = 0;       // Bytes/s or kbps
    int downstream = 0;     // Bytes/s or kbps
    int txBandwidth = 0;    // Raw RF TX bandwidth reported by SIYI
    int rxBandwidth = 0;    // Raw RF RX bandwidth reported by SIYI
    int rssi = -100;        // dBm (e.g. -60, -75, -85)
    int frequency = 0;      // MHz
    int channel = 0;
    qint64 timestampMs = 0;
    bool isAlive = false;
};

#endif // REMOTECONTROLLERSTATUS_H
