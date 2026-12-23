#include "EditorWindow.h"

#include <QCoreApplication>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>

#include "ClickOutsideDefocus.h"

EditorWindow::EditorWindow() {
    // Has to happen before the first Qt Quick Controls type is loaded.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    engine_.rootContext()->setContextProperty(QStringLiteral("envSetup"),
                                              &envSetup_);
    engine_.rootContext()->setContextProperty(QStringLiteral("tabFocusTracker"),
                                              &tabFocusTracker_);
    engine_.rootContext()->setContextProperty(
        QStringLiteral("appVersion"), QCoreApplication::applicationVersion());
    // loadFromModule is Qt 6.5+; fall back to a direct URL on older Qt
    // (Ubuntu 24.04 still ships Qt 6.4). Loaded by URL, Main.qml is not
    // associated with its module, so `import SchnelleUmlaute` (which provides
    // the Theme singleton) must find the embedded qmldir on an import path.
    // The build tree exposes it via the filesystem, but the installed binary
    // relies purely on the qrc, so add /qt/qml (the pinned RESOURCE_PREFIX)
    // explicitly. Without this the singleton is unresolved once installed and
    // every Theme.* binding is undefined.
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    engine_.loadFromModule("SchnelleUmlaute", "Main");
#else
    engine_.addImportPath(QStringLiteral("qrc:/qt/qml"));
    engine_.load(QUrl(QStringLiteral("qrc:/qt/qml/SchnelleUmlaute/Main.qml")));
#endif
    if (!isLoaded()) {
        return;
    }
    window_ = qobject_cast<QQuickWindow *>(engine_.rootObjects().first());
    if (window_) {
        window_->installEventFilter(new ClickOutsideDefocus(window_));
        window_->installEventFilter(&tabFocusTracker_);
    }
}

bool EditorWindow::isLoaded() const { return !engine_.rootObjects().isEmpty(); }
