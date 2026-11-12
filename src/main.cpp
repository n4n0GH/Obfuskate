// SPDX-License-Identifier: GPL-3.0-or-later
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QIcon>
#include <QImageReader>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QUrl>

#include <KAboutData>
#include <KLocalizedQmlContext>
#include <KLocalizedString>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    // QApplication (not QGuiApplication) so the Breeze desktop style can draw the controls
    QApplication app(argc, argv);
    KLocalizedString::setApplicationDomain(TRANSLATION_DOMAIN);

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle(u"org.kde.desktop"_s);
    }

    KAboutData about(u"obfuskate"_s,
                     i18nc("@title", "Obfuskate"),
                     QStringLiteral(APP_VERSION),
                     i18n("Censor private information in images and documents"),
                     KAboutLicense::GPL_V3,
                     i18n("© 2026 the Obfuskate contributors"));
    about.setOrganizationDomain("n4n0gh.github.io");
    about.setDesktopFileName(QStringLiteral(APP_ID));
    about.setOtherText(i18n("Inspired by Obfuscate for GNOME by Bilal Elmoussaoui."));
    KAboutData::setApplicationData(about);
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID)));

    // Scans and photos can be large; the default limit of 256 MB rejects some of them
    QImageReader::setAllocationLimit(2048);

    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    parser.addPositionalArgument(u"file"_s, i18n("Image or PDF document to open"), u"[file]"_s);
    parser.process(app);
    about.processCommandLine(&parser);

    QUrl initialFile;
    if (!parser.positionalArguments().isEmpty()) {
        initialFile = QUrl::fromUserInput(parser.positionalArguments().constFirst(), QDir::currentPath(), QUrl::AssumeLocalFile);
    }

    QQmlApplicationEngine engine;
    KLocalization::setupLocalizedContext(&engine);
    engine.setInitialProperties({{u"initialFile"_s, initialFile}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] {
        QCoreApplication::exit(1);
    }, Qt::QueuedConnection);
    engine.loadFromModule("io.github.n4n0gh.obfuskate", "Main");

    return app.exec();
}
