#ifndef PEERSTAT_H
#define PEERSTAT_H

#include <QString>
#include <QMetaType>

// Số liệu một peer SRT, do XBSRTFactory đo rồi đẩy sang. Dùng chung cho cả
// engine SRT (camera + C2) và phần router MPTCP, nên nằm ở common/ chứ không
// phải srt/.
//
// Đổi tên từ PeerStat (2026-11-30) vì chữ "SRT" trong tên gợi sai: struct
// này xuất hiện trong chữ ký của cả hai engine.
struct PeerStat {
    QString peerAddress;
    int peerPort = 0;
    qint64 msTimeStamp = 0;
    qint64 pktSentTotal = 0;
    qint64 pktRecvTotal = 0;
    int pktSndLossTotal = 0;
    int pktRcvLossTotal = 0;
    int pktRetransTotal = 0;
    qint64 byteSentTotal = 0;
    qint64 byteRecvTotal = 0;
    double mbpsSendRate = 0.0;
    double mbpsRecvRate = 0.0;
    double msRTT = 0.0;
    double mbpsBandwidth = 0.0;
    int pktSndDropTotal = 0;
    int pktRcvDropTotal = 0;
    bool isC2Only = false;
};

Q_DECLARE_METATYPE(PeerStat)

#endif // PEERSTAT_H
