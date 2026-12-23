#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>

#include "EditorWindow.h"
#include "SingleInstance.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(
        QStringLiteral("schnelle-umlaute-editor"));
    QGuiApplication::setOrganizationName(QStringLiteral("schnelle-umlaute"));
    QGuiApplication::setWindowIcon(
        QIcon::fromTheme(QStringLiteral("schnelle-umlaute-editor")));
    QGuiApplication::setApplicationVersion(
        QStringLiteral(SCHNELLE_UMLAUTE_VERSION));

    // Handle --version / --help before any window or single-instance work, so
    // both print and exit immediately regardless of a running editor instance.
    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Schnelle Umlaute profile editor"));
    parser.addHelpOption();    // -h / --help
    parser.addVersionOption(); // -v / --version
    parser.process(app);

    // Single-instance check before any UI work. Two editor windows
    // editing the same on-disk config would race on save and silently
    // overwrite each other; raise the existing window instead.
    if (!SingleInstance::acquireOrRaise()) {
        return 0;
    }

    const EditorWindow editor;
    if (!editor.isLoaded()) {
        return -1;
    }
    SingleInstance::registerOnWindow(editor.window());
    return app.exec();
}
