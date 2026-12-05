// tothefuture — vertical Cybertruck pinball game for Omarchy.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>

#include "backend.h"
#include "dmddisplayitem.h"
#include "playfielditem.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("tothefuture");
    app.setApplicationVersion("0.1.0");

    // Matches the window to tothefuture.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("tothefuture");
    app.setWindowIcon(QIcon::fromTheme("tothefuture", QIcon(":/tothefuture.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    qmlRegisterType<PlayfieldItem>("ToTheFuture", 1, 0, "PlayfieldItem");
    qmlRegisterType<DmdDisplayItem>("ToTheFuture", 1, 0, "DmdDisplayItem");

    Theme theme;
    Backend backend;

    // Optional lightweight play-session telemetry recorder (--record[=path] or TOTHEFUTURE_RECORD=1).
    QString recordPath = qEnvironmentVariable("TOTHEFUTURE_RECORD");
    if (recordPath == QLatin1String("1") || recordPath == QLatin1String("true"))
        recordPath = QStringLiteral("/tmp/tothefuture_session.jsonl");
    for (const QString &arg : app.arguments().mid(1)) {
        if (arg == QLatin1String("--record"))
            recordPath = QStringLiteral("/tmp/tothefuture_session.jsonl");
        else if (arg.startsWith(QLatin1String("--record=")))
            recordPath = arg.mid(9);
    }
    if (!recordPath.isEmpty())
        backend.enableTelemetry(recordPath);

    // Suspend audio & render loop immediately when the app loses focus or moves to another workspace.
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &backend,
                     [&backend](Qt::ApplicationState state) {
                         backend.setWindowActive(state == Qt::ApplicationActive);
                     });

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::refreshTranslations);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    return app.exec();
}
