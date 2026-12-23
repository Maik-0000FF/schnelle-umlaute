#ifndef SCHNELLE_UMLAUTE_EDITOR_EDITOR_WINDOW_H
#define SCHNELLE_UMLAUTE_EDITOR_EDITOR_WINDOW_H

#include <QQmlApplicationEngine>

#include "EnvSetup.h"
#include "TabFocusTracker.h"

class QQuickWindow;

// Builds the editor window: loads Main.qml with the context properties it
// needs and installs the window-level event filters. Needs a QGuiApplication.
// It leaves the single-instance registration on the session bus to the
// caller, so the window can also be created without touching D-Bus names.
class EditorWindow {
public:
    EditorWindow();

    // False when Main.qml could not be loaded; the engine has already logged
    // the errors.
    bool isLoaded() const;

    // The top-level window, or nullptr when loading failed.
    QQuickWindow *window() const { return window_; }

private:
    // The QML side refers to these two, so they are declared before the engine
    // and outlive it.
    EnvSetup envSetup_;
    TabFocusTracker tabFocusTracker_;
    QQmlApplicationEngine engine_;
    QQuickWindow *window_ = nullptr;
};

#endif
