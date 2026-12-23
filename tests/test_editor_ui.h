// Drives the real editor window in tests: finds rows, chips and drag handles
// on the Mappings page and simulates mouse and keyboard input.
//
// Rows are always looked up by their key. Never keep a row or chip pointer
// across a drop: the list may rebuild its delegates, and in a merged profile
// a row can even move.

#ifndef SCHNELLE_UMLAUTE_TESTS_TEST_EDITOR_UI_H
#define SCHNELLE_UMLAUTE_TESTS_TEST_EDITOR_UI_H

#include <QAbstractItemModel>
#include <QMetaObject>
#include <QPoint>
#include <QPointF>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QWheelEvent>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>

#include "EditorWindow.h"

namespace schnelle_umlaute_tests {

// Upper bound for anything the tests wait for. Only reached on failure, so it
// is generous enough for a sanitizer build on a loaded machine.
constexpr int kWaitMs = 30000;
// Between two simulated pointer moves.
constexpr int kMoveMs = 4;
constexpr int kMoveSteps = 20;
constexpr int kPollMs = 20;
// Unchanged polls in a row after which the page counts as settled.
constexpr int kStablePolls = 8;
constexpr int kWheelNotch = 120;
// Left part of a chip, away from its remove button.
constexpr qreal kChipGrabX = 8;

class EditorUi {
public:
    using Predicate = std::function<bool(QQuickItem *)>;

    // Opens the editor on the Mappings page. Check isReady() afterwards.
    EditorUi() {
        window_ = editor_.window();
        if (!window_) {
            return;
        }
        window_->requestActivate();
        if (!QTest::qWaitForWindowActive(window_)) {
            return;
        }
        tab_ = find(window_->contentItem(), [](const QQuickItem *item) {
            return item->property("modelData").toString() == "Mappings" &&
                   item->property("active").isValid();
        });
        if (!tab_) {
            return;
        }
        click(centre(tab_));
        list_ = find(window_->contentItem(), [](const QQuickItem *item) {
            return item->property("currentRow").isValid();
        });
        settle();
    }

    bool isReady() const { return list_ && list_->isVisible() && model(); }
    QQuickWindow *window() const { return window_; }
    QQuickItem *list() const { return list_; }
    QQuickItem *tab() const { return tab_; }

    // --- Page state ---

    qreal number(const char *name) const {
        return list_->property(name).toReal();
    }
    qreal scrollY() const { return number("contentY"); }
    qreal height() const { return list_->height(); }
    qreal edgeZone() const { return number("dragScrollMargin"); }
    int currentRow() const { return list_->property("currentRow").toInt(); }
    int editingRow() const { return list_->property("editingIndex").toInt(); }
    int draggedRow() const {
        return list_->property("draggedRowIndex").toInt();
    }
    bool listHasFocus() const {
        return list_->property("listHasFocus").toBool();
    }
    QQuickItem *header() const {
        return list_->property("headerItem").value<QQuickItem *>();
    }
    QQuickItem *draggedChip() const {
        return list_->property("draggedChip").value<QQuickItem *>();
    }
    // Text field of the "New mapping" card: 0 is the key, 1 the output.
    QQuickItem *addField(int index) const {
        auto *card = header()->property("addCard").value<QQuickItem *>();
        return findAll(card, isTextInput).value(index);
    }
    static bool isTextInput(const QQuickItem *item) {
        return item->inherits("QQuickTextInput");
    }

    // --- Model ---

    QAbstractItemModel *model() const {
        return list_->property("model").value<QAbstractItemModel *>();
    }
    int count() const { return model()->rowCount(); }
    QString keyAt(int row) const { return data(row, "input").toString(); }
    int indexOf(const QString &key) const {
        for (int row = 0; row < count(); ++row) {
            if (keyAt(row) == key) {
                return row;
            }
        }
        return -1;
    }
    QStringList keys() const {
        QStringList result;
        for (int row = 0; row < count(); ++row) {
            result << keyAt(row);
        }
        return result;
    }
    // The variants of a key, in a merged profile those of all sources.
    QStringList variants(const QString &key) const {
        const int row = indexOf(key);
        if (row < 0) {
            return {};
        }
        const QVariantList composed = data(row, "composedVariants").toList();
        if (composed.isEmpty()) {
            return data(row, "output").toString().split(',');
        }
        QStringList result;
        for (const QVariant &variant : composed) {
            result << variant.toMap().value("value").toString();
        }
        return result;
    }

    // --- Items ---

    // Rows that currently exist, from top to bottom.
    QList<QQuickItem *> rows() const {
        auto result = findAll(list_, [](const QQuickItem *item) {
            return item->property("rowIndex").isValid() &&
                   item->property("inputText").isValid() && item->isVisible();
        });
        std::sort(result.begin(), result.end(),
                  [this](const QQuickItem *a, const QQuickItem *b) {
                      return top(a) < top(b);
                  });
        return result;
    }
    QQuickItem *row(const QString &key) const {
        const auto all = rows();
        for (QQuickItem *item : all) {
            if (keyOf(item) == key) {
                return item;
            }
        }
        return nullptr;
    }
    static QString keyOf(const QQuickItem *row) {
        return row->property("inputText").toString();
    }
    static QQuickItem *handle(QQuickItem *row) {
        return find(row, [](const QQuickItem *item) {
            return item->objectName() == "dragHandle";
        });
    }
    QQuickItem *chip(const QString &key, const QString &variant) const {
        QQuickItem *item = row(key);
        return item ? find(item,
                           [&variant](const QQuickItem *child) {
                               return child->isVisible() &&
                                      chipVariant(child) == variant;
                           })
                    : nullptr;
    }

    // --- Geometry, in list coordinates (0 is the upper edge of the page) ---

    qreal top(const QQuickItem *item) const {
        return item->mapToItem(list_, QPointF(0, 0)).y();
    }
    qreal bottom(const QQuickItem *item) const {
        return top(item) + item->height();
    }
    qreal middle(const QQuickItem *item) const {
        return top(item) + item->height() / 2;
    }
    bool isFullyVisible(const QQuickItem *item) const {
        constexpr qreal tolerance = 1;
        return item && top(item) >= -tolerance &&
               bottom(item) <= height() + tolerance;
    }
    static QPoint centre(const QQuickItem *item) {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2))
            .toPoint();
    }
    static QPoint grabPoint(const QQuickItem *chip) {
        return chip->mapToScene(QPointF(kChipGrabX, chip->height() / 2))
            .toPoint();
    }
    // Part of a row between the chips and the buttons.
    static QPoint freeSpot(const QQuickItem *row) {
        return row->mapToScene(QPointF(row->width() * 0.6, row->height() / 2))
            .toPoint();
    }
    int sceneY(qreal listY) const {
        return qRound(list_->mapToScene(QPointF(0, listY)).y());
    }

    // --- Scrolling ---

    // Waits until neither the scroll position nor the layout changes any more.
    void settle() const {
        qreal lastY = NAN;
        qreal lastHeight = NAN;
        for (int stable = 0, waited = 0;
             stable < kStablePolls && waited < kWaitMs; waited += kPollMs) {
            QTest::qWait(kPollMs);
            const bool same =
                scrollY() == lastY && number("contentHeight") == lastHeight;
            stable = same ? stable + 1 : 0;
            lastY = scrollY();
            lastHeight = number("contentHeight");
        }
    }
    // Rounded, because the list snaps to whole pixels on the next click.
    void scrollTo(qreal y) const {
        list_->setProperty("contentY", qRound(y));
        settle();
    }
    void scrollToTop() const {
        QMetaObject::invokeMethod(list_, "positionViewAtBeginning");
        settle();
    }
    void scrollToEnd() const {
        QMetaObject::invokeMethod(list_, "positionViewAtEnd");
        settle();
    }
    // Puts the middle of a row at the given height of the page. Rows of
    // different heights shift while the list creates them, hence the retries.
    // Returns false when the row does not get there.
    [[nodiscard]] bool scrollRowTo(const QString &key, qreal listY) const {
        constexpr int listViewCenter = 1; // ListView.Center
        constexpr int attempts = 5;
        for (int i = 0; i < attempts; ++i) {
            const QQuickItem *item = row(key);
            if (!item) {
                QMetaObject::invokeMethod(list_, "positionViewAtIndex",
                                          Q_ARG(int, indexOf(key)),
                                          Q_ARG(int, listViewCenter));
                settle();
                continue;
            }
            if (qAbs(middle(item) - listY) < 1) {
                return true;
            }
            scrollTo(scrollY() + middle(item) - listY);
        }
        const QQuickItem *item = row(key);
        return item && qAbs(middle(item) - listY) < 1;
    }
    // Long enough for the drag auto-scroll to have moved the page.
    void waitForAutoScroll() const {
        constexpr int ticks = 20;
        QTest::qWait(list_->property("dragScrollIntervalMs").toInt() * ticks);
    }

    // --- Input ---

    void click(QPoint point) const {
        QTest::mouseMove(window_, point);
        QTest::mouseClick(window_, Qt::LeftButton, Qt::NoModifier, point);
    }
    void press(QPoint point) {
        QTest::mouseMove(window_, point);
        QTest::mousePress(window_, Qt::LeftButton, Qt::NoModifier, point);
        pointer_ = point;
    }
    void moveTo(QPoint point) {
        const QPoint start = pointer_;
        for (int step = 1; step <= kMoveSteps; ++step) {
            pointer_ = start + (point - start) * step / kMoveSteps;
            QTest::mouseMove(window_, pointer_);
            QTest::qWait(kMoveMs);
        }
    }
    void moveBy(int dx, int dy) { moveTo(pointer_ + QPoint(dx, dy)); }
    void release() {
        QTest::mouseRelease(window_, Qt::LeftButton, Qt::NoModifier, pointer_);
    }
    void wheel(int notches) const {
        const QPointF point =
            list_->mapToScene(QPointF(list_->width() / 2, height() / 2));
        QWheelEvent event(point, window_->mapToGlobal(point), QPoint(),
                          QPoint(0, notches * kWheelNotch), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        // Without a timestamp the list ignores the event.
        static quint64 timestamp = 0;
        timestamp += kWheelNotch;
        event.setTimestamp(timestamp);
        QCoreApplication::sendEvent(window_, &event);
    }
    void key(Qt::Key key,
             Qt::KeyboardModifiers modifiers = Qt::NoModifier) const {
        QTest::keyClick(window_, key, modifiers);
    }
    void type(const QString &text) const {
        for (const QChar c : text) {
            QTest::keyClick(window_, c.toLatin1());
        }
    }

    // --- Search ---

    static QQuickItem *find(QQuickItem *root, const Predicate &matches) {
        if (matches(root)) {
            return root;
        }
        const auto children = root->childItems();
        for (QQuickItem *child : children) {
            if (QQuickItem *found = find(child, matches)) {
                return found;
            }
        }
        return nullptr;
    }
    static QList<QQuickItem *> findAll(QQuickItem *root,
                                       const Predicate &matches) {
        QList<QQuickItem *> result;
        if (matches(root)) {
            result << root;
        }
        const auto children = root->childItems();
        for (QQuickItem *child : children) {
            result << findAll(child, matches);
        }
        return result;
    }

private:
    QVariant data(int row, const QByteArray &role) const {
        return model()->index(row, 0).data(model()->roleNames().key(role));
    }
    // The value of a chip, normal or in a merged profile; empty for any other
    // item.
    static QString chipVariant(const QQuickItem *item) {
        if (item->property("sourceInput").isValid()) {
            return item->property("variant").toString();
        }
        return item->property("cOwnerRow").isValid()
                   ? item->property("cValue").toString()
                   : QString();
    }

    EditorWindow editor_;
    QQuickWindow *window_ = nullptr;
    QQuickItem *tab_ = nullptr;
    QQuickItem *list_ = nullptr;
    QPoint pointer_;
};

} // namespace schnelle_umlaute_tests

#endif
