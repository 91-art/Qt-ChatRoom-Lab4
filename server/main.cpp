#include <QApplication>
#include <QCommandLineParser>
#include <QFont>
#include <QRegularExpression>
#include <QTimer>

#include "protocol.h"
#include "serverwindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("ChatServer"));

    QFont font(QStringLiteral("Microsoft YaHei UI"), 9);
    font.setStyleHint(QFont::SansSerif);
    app.setFont(font);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("实验4 多线程聊天室服务器"));
    parser.addHelpOption();
    QCommandLineOption portOpt({QStringLiteral("p"), QStringLiteral("port")},
                               QStringLiteral("监听端口"), QStringLiteral("port"),
                               QString::number(proto::kDefaultPort));
    QCommandLineOption geometryOpt(QStringLiteral("geometry"), QStringLiteral("窗口几何 WxH+X+Y"),
                                   QStringLiteral("geometry"));
    QCommandLineOption autostartOpt(QStringLiteral("autostart"), QStringLiteral("启动后自动开始监听"));
    QCommandLineOption logOpt(QStringLiteral("log"), QStringLiteral("服务器日志文件路径"), QStringLiteral("path"));
    parser.addOptions({portOpt, geometryOpt, autostartOpt, logOpt});
    parser.process(app);

    ServerWindow w;
    if (parser.isSet(logOpt))
        w.setLogFile(parser.value(logOpt));
    const quint16 port = parser.value(portOpt).toUShort();
    if (port >= 1024)
        w.setPort(port);

    const QString geo = parser.value(geometryOpt);
    if (!geo.isEmpty()) {
        static const QRegularExpression re(QStringLiteral("^(\\d+)x(\\d+)\\+(-?\\d+)\\+(-?\\d+)$"));
        const auto m = re.match(geo);
        if (m.hasMatch()) {
            w.setGeometry(m.captured(3).toInt(), m.captured(4).toInt(),
                          m.captured(1).toInt(), m.captured(2).toInt());
        }
    }

    w.show();
    if (parser.isSet(autostartOpt)) {
        QTimer::singleShot(400, &w, [&w, port]() { w.startListening(port); });
    }
    return app.exec();
}
