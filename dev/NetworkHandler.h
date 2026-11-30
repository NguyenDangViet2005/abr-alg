#ifndef NETWORKHANDLER_H
#define NETWORKHANDLER_H

#include <QObject>
#include <QUdpSocket>
#include "../common/PeerStat.h"

#include "../common/ABRConfigs.h"

class NetworkHandler : public QObject
{
    Q_OBJECT
public:
    explicit NetworkHandler(QObject *parent = nullptr);
    ~NetworkHandler();

    void start(quint16 port = SRT_ABR_QOS_UDP_PORT);
    void stop();

signals:
    void onQosDataReceived(const QVector<PeerStat> &peers);
    void onC2DataReceived(const QVector<PeerStat> &peers);

private slots:
    void handleUdpReadyRead();

private:
    void parsePrefixDatagram(const QByteArray &data);
    PeerStat parsePeerEntry(const QString &entry);
    QUdpSocket *m_udpSocket;
};

#endif // NETWORKHANDLER_H