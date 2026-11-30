#ifndef SIYILINKHANDLER_H
#define SIYILINKHANDLER_H

#include <QObject>
#include <QUdpSocket>
#include <QTimer>
#include "RemoteControllerStatus.h"
#include "../common/ABRConfigs.h"

class SiyiLinkHandler : public QObject
{
    Q_OBJECT
public:
    explicit SiyiLinkHandler(QObject *parent = nullptr);
    ~SiyiLinkHandler();

    void start(const QString &auIp = SIYI_AU_DEFAULT_IP,
               quint16 auPort = SIYI_AU_DEFAULT_PORT,
               quint16 localPort = SIYI_LOCAL_DEFAULT_PORT);
    void stop();

    const RemoteControllerStatus& currentStat() const { return m_lastStat; }

signals:
    void onSiyiLinkUpdated(const RemoteControllerStatus &stat);
    void onSiyiLinkLost();

private slots:
    void handleUdpReadyRead();
    void sendPollRequest();
    void checkLinkWatchdog();

private:
    bool parseResponse(const QByteArray &data, RemoteControllerStatus &outStat);

    QUdpSocket *m_udpSocket;
    QTimer *m_pollTimer;
    QTimer *m_watchdogTimer;

    QString m_auIp;
    quint16 m_auPort;
    quint16 m_localPort;

    RemoteControllerStatus m_lastStat;
    qint64 m_lastResponseTime;
    qint64 m_lastInvalidRfLogTime = 0;
    bool m_isLinkAlive;
};

#endif // SIYILINKHANDLER_H
