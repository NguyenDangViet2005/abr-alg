#include <QCoreApplication>
#include <QCommandLineParser>
#include "XBQoSService.h"
#include "common/ABRConfigs.h"
#include "common/PeerStat.h"
#include "mptcp/RouterInterfaceStat.h"
#include "dev/LogUploader.h"
#include "dev/RemoteControllerStatus.h"
#ifdef Q_OS_UNIX
#include <QSocketNotifier>
#include <unistd.h>
#endif

int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    QCoreApplication::setApplicationName("XBQoSService");
    QCoreApplication::setApplicationVersion("1.0");

    // XBQoSService has NO config file, and one must not be invented: the
    // router owns config.ini and regenerating it is forbidden. CLI args are
    // the smallest mechanism that turns the debug channel on.
    QCommandLineParser cli;
    cli.setApplicationDescription("XBQoS adaptive bitrate service");
    cli.addHelpOption();
    cli.addVersionOption();
    const QCommandLineOption optQosDebug(
        "qos-debug", "Stream QoS debug records (QS format) to the dashboard + file.");
    const QCommandLineOption optHost(
        "qos-debug-host", "Dashboard host.", "host", QOS_DEBUG_DEFAULT_HOST);
    const QCommandLineOption optPort(
        "qos-debug-port", "Dashboard UDP port.", "port",
        QString::number(QOS_DEBUG_DEFAULT_PORT));
    const QCommandLineOption optDir(
        "qos-debug-log-dir", "Directory for .qsdb session files.", "dir",
        QOS_DEBUG_DEFAULT_DIR);
    cli.addOption(optQosDebug);
    cli.addOption(optHost);
    cli.addOption(optPort);
    cli.addOption(optDir);

    // Phase 09 (headroom): the router ABR's steady-state cap, as a PERCENT of the
    // learned ceiling (or of maxAbr when none is learned). Default 80 = reserve
    // 20% of the link for other tasks. Clamped to [50,100] by the ABR instance.
    const QCommandLineOption optHeadroom(
        "abr-headroom", "Router-ABR steady-state cap as a percent of the ceiling (50-100).",
        "pct", QString::number(ABR_HEADROOM_FACTOR_PCT));
    cli.addOption(optHeadroom);

    const QCommandLineOption optDisableAbr(
        "disable-abr", "Observe QoS and ABR decisions without sending camera commands.");
    cli.addOption(optDisableAbr);

    const QCommandLineOption optEnable(
        "enable", "Select exactly one adaptation protocol: srt or tcp.", "protocol");
    cli.addOption(optEnable);

    // One-shot log upload. When set, the service does NOT start: it finds the
    // newest .qsdb in --qos-debug-log-dir, POSTs it to the given host:port, and
    // exits. The log dir is REUSED (not a separate flag) — the same directory
    // QoSDebugSender writes to, so the two stay in sync by construction.
    const QCommandLineOption optUpload(
        "upload", "Upload the latest .qsdb log to <host>:<port>, then exit.",
        "host:port");
    cli.addOption(optUpload);
    QStringList arguments = a.arguments();
    for (QString &argument : arguments) {
        if (argument.startsWith("--enable:")) {
            argument.replace(0, QString("--enable:").size(), "--enable=");
        }
    }
    cli.process(arguments);

    // ── One-shot upload mode ──
    // Runs BEFORE any service construction: no ABR factory, no UDP listeners,
    // no camera socket. The event loop only runs to drive the HTTP reply.
    if (cli.isSet(optUpload)) {
        LogUploader uploader;
        QObject::connect(&uploader, &LogUploader::finished,
                         &a, [](bool ok, const QString &msg) {
            if (ok) {
                qInfo().noquote() << QString("[LogUpload] OK: %1").arg(msg);
            } else {
                qWarning().noquote() << QString("[LogUpload] FAILED: %1").arg(msg);
            }
            QCoreApplication::exit(ok ? 0 : 1);
        });
        uploader.uploadLatest(cli.value(optDir), cli.value(optUpload));
        return QCoreApplication::exec();
    }

    const QString protocol = cli.value(optEnable).trimmed().toLower();
    if (protocol != "srt" && protocol != "tcp") {
        qCritical().noquote() << "Missing or invalid protocol. Use --enable:srt or --enable:tcp";
        return 2;
    }

    qRegisterMetaType<PeerStat>("PeerStat");
    qRegisterMetaType<QVector<PeerStat>>("QVector<PeerStat>");
    qRegisterMetaType<RemoteControllerStatus>("RemoteControllerStatus");

    // Registered for the same reason as the two above, even though the
    // router-row connections are currently DIRECT (handler, factory and the
    // service all live in this thread). A later moveToThread would turn them
    // queued, and an unregistered type fails at RUNTIME with the emission
    // dropped — not at compile time.
    qRegisterMetaType<RouterInterfaceStat>("RouterInterfaceStat");

    XBQoSService qosService;
    qosService.setProtocolMode(protocol == "srt"
                                   ? XBQoSService::ProtocolMode::Srt
                                   : XBQoSService::ProtocolMode::Tcp);

    // ── Router ABR interface list ──
    // MUST mirror the router's own `interfaces=` in config.ini. The router's
    // id-60 rows carry those names, so it is the list this service must
    // declare. Declaring only one of them drops the rest before the ABR sees
    // them ("unknown iface" warning), and a dropped link publishes
    // br=0 / max=0 / ceil=0 / cap=0 on the dashboard — it has no ABR instance
    // to compute a bitrate. A name declared here but never seen (or seen but
    // not declared) surfaces as the "unknown iface" warning in
    // ABRFactory::handleRouterRow.
    //
    // Topology 2026-10-23: two cellular modems plus one wired link. Was
    // eth1/eth2/wlan0 up to 2026-10-16. The router-side `interfaces=` must be
    // changed to match, or every row arrives under a name this list rejects.
    //
    // XBQoSService has no config file of its own; this line IS the config.
    // Adding an interface is one entry here — nothing else changes.
    //
    // isC2Configured mirrors the router's `c2Port=6974` (set = C2 deployed). It
    // is a GLOBAL fact — whether C2 exists at all — NOT "this link's C2 subflow
    // is alive".
    //
    // It is currently INERT: the port is xbfirm's algorithm verbatim, and that
    // algorithm has no C2 branch to gate on — the flag is stored and logged by
    // XBAdaptiveBitrateStreaming, nothing more. (The old C2 4-state machine and
    // decideBitrate, which DID read it, were deleted in Phase 03.) Keep it wired
    // so the topology fact reaches the instance; there is no switch to flip yet.
    constexpr bool C2_DEPLOYED = false;
    qosService.setRouterAbrInterfaces({"wwan0", "wwan1", "eth1"}, C2_DEPLOYED);

    // Phase 09 (headroom): apply the CLI override (or the #define default).
    qosService.setAbrHeadroomPct(cli.value(optHeadroom).toInt());

    const bool monitorControl = qEnvironmentVariableIntValue("XB_QOS_MONITOR_ABR") == 1;
    qosService.setAbrDisabled(cli.isSet(optDisableAbr) || monitorControl);

    qosService.setQosDebug(cli.isSet(optQosDebug),
                           cli.value(optHost),
                           static_cast<quint16>(cli.value(optPort).toUShort()),
                           cli.value(optDir));

    qosService.start();

#ifdef Q_OS_UNIX
    if (monitorControl && isatty(STDIN_FILENO)) {
        auto *input = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, &qosService);
        QObject::connect(input, &QSocketNotifier::activated, &qosService,
                         [input, &qosService, line = QByteArray()]() mutable {
            char buffer[256];
            const auto size = read(STDIN_FILENO, buffer, sizeof(buffer));
            if (size <= 0) {
                input->setEnabled(false);
                return;
            }
            line.append(buffer, size);
            qsizetype newline;
            while ((newline = line.indexOf('\n')) >= 0) {
                const auto command = line.left(newline).trimmed();
                line.remove(0, newline + 1);
                if (command == "# XB_ABR_ENABLE") {
                    qosService.setAbrDisabled(false);
                    qInfo().noquote() << "[XB_ABR] active";
                } else if (command == "# XB_ABR_DISABLE") {
                    qosService.setAbrDisabled(true);
                    qInfo().noquote() << "[XB_ABR] observe";
                }
            }
            if (line.size() > 4096) line.clear();
        });
        qInfo().noquote() << "[XB_ABR] observe";
    }
#endif

    return QCoreApplication::exec();
}
