#ifndef SCHNELLE_UMLAUTE_EDITOR_TAB_FOCUS_TRACKER_H
#define SCHNELLE_UMLAUTE_EDITOR_TAB_FOCUS_TRACKER_H

#include <QEvent>
#include <QKeyEvent>
#include <QObject>
#include <QQuickWindow>

// Tracks whether the most recent input that moved focus inside a QQuickWindow
// was plain Tab / Shift+Tab, exposing it as a Q_PROPERTY so QML can inspect it
// on Qt 6.4 (where QQuickItem lacks focusReason and dynamic QObject properties
// are not reliably visible). Window refocus, mouse clicks, and touch input
// clear it so off-screen header auto-scrolling runs only during Tab traversal.
class TabFocusTracker : public QObject {
    Q_OBJECT
    Q_PROPERTY(
        bool lastFocusByTab READ lastFocusByTab NOTIFY lastFocusByTabChanged)

public:
    explicit TabFocusTracker(QObject *parent = nullptr) : QObject(parent) {}

    bool lastFocusByTab() const { return lastFocusByTab_; }

    void setLastFocusByTab(bool value) {
        if (lastFocusByTab_ == value) {
            return;
        }
        lastFocusByTab_ = value;
        Q_EMIT lastFocusByTabChanged();
    }

Q_SIGNALS:
    void lastFocusByTabChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (!qobject_cast<QQuickWindow *>(watched)) {
            return QObject::eventFilter(watched, event);
        }
        switch (event->type()) {
        case QEvent::KeyPress: {
            const auto *ke = static_cast<QKeyEvent *>(event);
            const bool plainTab =
                (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab) &&
                !(ke->modifiers() &
                  (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
            setLastFocusByTab(plainTab);
            break;
        }
        case QEvent::MouseButtonPress:
        case QEvent::TouchBegin:
        case QEvent::Wheel:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::WindowActivate:
        case QEvent::WindowDeactivate:
            setLastFocusByTab(false);
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    bool lastFocusByTab_ = false;
};

#endif
