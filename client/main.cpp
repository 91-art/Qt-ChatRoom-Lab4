#include <QApplication>
#include <QCommandLineParser>
#include <QFont>
#include <QRegularExpression>
#include <QTimer>

#include "clientwindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("ChatClient"));

    QFont font(QStringLiteral("Microsoft YaHei UI"), 9);
    font.setStyleHint(QFont::SansSerif);
    app.setFont(font);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("实验4 多线程聊天室客户端"));
    parser.addHelpOption();
    QCommandLineOption nameOpt(QStringLiteral("name"), QStringLiteral("登录昵称"), QStringLiteral("name"));
    QCommandLineOption hostOpt(QStringLiteral("host"), QStringLiteral("服务器地址"), QStringLiteral("host"),
                               QStringLiteral("127.0.0.1"));
    QCommandLineOption portOpt({QStringLiteral("p"), QStringLiteral("port")}, QStringLiteral("服务器端口"),
                               QStringLiteral("port"), QString::number(proto::kDefaultPort));
    QCommandLineOption geometryOpt(QStringLiteral("geometry"), QStringLiteral("窗口几何 WxH+X+Y"),
                                   QStringLiteral("geometry"));
    QCommandLineOption autoconnectOpt(QStringLiteral("autoconnect"), QStringLiteral("启动后自动点击连接"));
    parser.addOptions({nameOpt, hostOpt, portOpt, geometryOpt, autoconnectOpt});
    parser.process(app);

    ClientWindow w;
    if (parser.isSet(nameOpt))
        w.setNickname(parser.value(nameOpt));
    w.setHostPort(parser.value(hostOpt), parser.value(portOpt).toUShort());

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
    if (parser.isSet(autoconnectOpt)) {
        QTimer::singleShot(800, &w, [&w]() { w.autoConnect(); });
    }
    return app.exec();
}
