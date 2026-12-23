// UI tests for the Mappings page: scrolling, keyboard use and dragging of rows
// and chips in the real editor window, on the offscreen platform.
//
// The test never touches the user's setup: home, config, cache, data and
// runtime dir are temporary, and the session bus address is invalid.
// Every case opens its own window on freshly written profiles.

#include "test_editor_ui.h"
#include "test_tempdir.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QStyleHints>
#include <QtTest>

#include <memory>

using schnelle_umlaute_tests::EditorUi;
using schnelle_umlaute_tests::kPollMs;
using schnelle_umlaute_tests::kWaitMs;
using schnelle_umlaute_tests::TempXdgConfigHome;

namespace {

constexpr int kWheelNotches = 5;
// Variants of a row that is several lines high.
constexpr int kTallRowVariants = 40;
constexpr int kTallRowEvery = 4;
constexpr int kMergedRows = 20;

TempXdgConfigHome *g_tempdir = nullptr;
QStringList g_qmlErrors;
QtMessageHandler g_defaultHandler = nullptr;

void collectQmlErrors(QtMsgType type, const QMessageLogContext &context,
                      const QString &message) {
    if (message.contains("qrc:") || message.contains("Binding loop")) {
        g_qmlErrors << message;
    }
    g_defaultHandler(type, context, message);
}

QString homePath(const char *name) {
    return QString::fromStdString(g_tempdir->path()) + "/home/" + name;
}

void writeFile(const QString &name, const QStringList &lines) {
    const QString path = QString::fromStdString(g_tempdir->path()) +
                         "/fcitx5/schnelle-umlaute/" + name;
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write((lines.join('\n') + '\n').toUtf8());
}

// a to z, A to Z: more rows than fit on several pages.
QStringList testKeys() {
    QStringList keys;
    for (const char first : {'a', 'A'}) {
        for (char offset = 0; offset < 26; ++offset) {
            keys << QString(
                QChar::fromLatin1(static_cast<char>(first + offset)));
        }
    }
    return keys;
}

// "a=a1,a2" and so on, so every variant exists only once.
QString mappingLine(const QString &key, int variants) {
    QStringList values;
    for (int i = 1; i <= variants; ++i) {
        values << key + QString::number(i);
    }
    return key + '=' + values.join(',');
}

QStringList evenRows() {
    QStringList lines;
    const QStringList keys = testKeys();
    for (const QString &key : keys) {
        lines << mappingLine(key, 2);
    }
    return lines;
}

QStringList mixedRows() {
    QStringList lines;
    const QStringList keys = testKeys();
    for (int i = 0; i < keys.size(); ++i) {
        const bool tall = i % kTallRowEvery == 1;
        lines << mappingLine(keys[i], tall ? kTallRowVariants : 2);
    }
    return lines;
}

// The default profile plus a second one, reached with Ctrl+PgDn.
void writeSecondProfile(const QStringList &lines) {
    writeFile("profiles/second.txt", lines);
    writeFile("profiles.conf",
              {"Active=Standard", "", "[Profiles/0]", "Name=Standard",
               "File=mappings.txt", "", "[Profiles/1]", "Name=Second",
               "File=profiles/second.txt"});
}

// Shows both profiles merged: every row also carries "x" and "y".
void writeMergedProfile() {
    QStringList lines;
    const QStringList keys = testKeys().mid(0, kMergedRows);
    for (const QString &key : keys) {
        lines << key + "=x,y";
    }
    writeSecondProfile(lines);
    writeFile("merge.conf",
              {"base=mappings.txt", "source=profiles/second.txt"});
}

void addEdgeRows() {
    QTest::addColumn<bool>("top");
    QTest::newRow("top") << true;
    QTest::newRow("bottom") << false;
}

} // namespace

class TestMappingsPage : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();

    void opensAtTheTop();
    void openingShowsRows();
    void wheelScrollsCardsAndRows();
    void onlyNearbyRowsExist();
    void hoverHighlightsRow();
    void clickOnFirstRowKeepsPosition();
    void windowSwitchKeepsPosition();

    void tabShowsEveryControl();
    void arrowKeysKeepRowVisible();
    void arrowKeyJumpsFromTopToFarRow_data();
    void arrowKeyJumpsFromTopToFarRow();
    void altArrowMovesRow();
    void editingKeepsPosition_data();
    void editingKeepsPosition();
    void deleteWorksOnFarRow();
    void addShortcutFocusesKeyField();
    void addingKeepsFocusInKeyField();
    void profileSwitchKeepsTyping();
    void shorterProfileKeepsListKeys();

    void pressedHandleAtEdgeDoesNotScroll_data();
    void pressedHandleAtEdgeDoesNotScroll();
    void handleDragReordersRows();
    void rowHeldBeyondEdgeReachesEnd_data();
    void rowHeldBeyondEdgeReachesEnd();

    void chipReordersWithinRow();
    void chipMovesToOtherRow();
    void chipMovesToFarRow();
    void sidewaysChipDragDoesNotScroll_data();
    void sidewaysChipDragDoesNotScroll();
    void chipPulledTowardsEdgeScrolls_data();
    void chipPulledTowardsEdgeScrolls();
    void chipDroppedBetweenRowsLands_data();
    void chipDroppedBetweenRowsLands();

private:
    [[nodiscard]] bool open() {
        ui_ = std::make_unique<EditorUi>();
        return ui_->isReady();
    }

    std::unique_ptr<EditorUi> ui_;
};

void TestMappingsPage::init() {
    g_tempdir->reset();
    g_qmlErrors.clear();
    for (const char *name : {"", "cache", "data", "run"}) {
        QVERIFY(QDir().mkpath(homePath(name)));
    }
    QVERIFY(QFile::setPermissions(homePath("run"), QFile::ReadOwner |
                                                       QFile::WriteOwner |
                                                       QFile::ExeOwner));
    writeFile("mappings.txt", evenRows());
}

void TestMappingsPage::cleanup() {
    ui_.reset();
    QVERIFY2(g_qmlErrors.isEmpty(), qPrintable(g_qmlErrors.join('\n')));
}

// --- Scrolling and mouse ---

void TestMappingsPage::opensAtTheTop() {
    QVERIFY(open());
    QCOMPARE(ui_->scrollY(), ui_->number("originY"));
    QVERIFY(qAbs(ui_->top(ui_->header())) < 1);
    QTRY_VERIFY(!ui_->rows().isEmpty());
}

// In a window with room below the cards the rows are there without scrolling.
void TestMappingsPage::openingShowsRows() {
    QVERIFY(open());
    ui_->window()->resize(ui_->window()->width(),
                          ui_->window()->height() + qRound(ui_->height()));
    QTRY_VERIFY(ui_->isFullyVisible(ui_->row("a")));
    QTRY_VERIFY(ui_->isFullyVisible(ui_->row("b")));
    QCOMPARE(ui_->scrollY(), ui_->number("originY"));
}

void TestMappingsPage::wheelScrollsCardsAndRows() {
    QVERIFY(open());
    ui_->scrollToTop();
    const qreal headerTop = ui_->top(ui_->header());
    ui_->wheel(-kWheelNotches);
    ui_->settle();
    const qreal scrolled = headerTop - ui_->top(ui_->header());
    QVERIFY(scrolled > 0);
    // The first row starts right below the cards, before and after scrolling.
    QVERIFY(ui_->scrollRowTo("a", ui_->height() / 2));
    QCOMPARE(ui_->top(ui_->row("a")), ui_->bottom(ui_->header()));
}

void TestMappingsPage::onlyNearbyRowsExist() {
    QVERIFY(open());
    ui_->scrollToTop();
    QVERIFY(ui_->rows().size() < ui_->count());
    ui_->scrollToEnd();
    QVERIFY(ui_->isFullyVisible(ui_->row("Z")));
}

void TestMappingsPage::hoverHighlightsRow() {
    QVERIFY(open());
    for (const char *key : {"m", "n"}) {
        QVERIFY(ui_->scrollRowTo(key, ui_->height() / 2));
        const QPoint spot = EditorUi::freeSpot(ui_->row(key));
        QTest::mouseMove(ui_->window(), spot - QPoint(1, 0));
        QTest::mouseMove(ui_->window(), spot);
        QTRY_VERIFY(ui_->row(key)->property("highlighted").toBool());
        int highlighted = 0;
        const auto rows = ui_->rows();
        for (const QQuickItem *row : rows) {
            highlighted += row->property("highlighted").toBool() ? 1 : 0;
        }
        QCOMPARE(highlighted, 1);
    }
}

void TestMappingsPage::clickOnFirstRowKeepsPosition() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("a", ui_->height() / 2));
    const qreal before = ui_->scrollY();
    ui_->click(EditorUi::freeSpot(ui_->row("a")));
    QTRY_COMPARE(ui_->currentRow(), 0);
    ui_->settle();
    QCOMPARE(ui_->scrollY(), before);
}

void TestMappingsPage::windowSwitchKeepsPosition() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("c", ui_->height() / 2));
    ui_->click(EditorUi::freeSpot(ui_->row("c")));
    QTRY_VERIFY(ui_->listHasFocus());
    ui_->scrollToEnd();
    const qreal before = ui_->scrollY();

    QWindow other;
    other.resize(100, 100);
    other.show();
    other.requestActivate();
    QTRY_VERIFY(!ui_->window()->isActive());
    ui_->window()->requestActivate();
    QTRY_VERIFY(ui_->window()->isActive());
    ui_->settle();
    QCOMPARE(ui_->scrollY(), before);
}

// --- Keyboard ---

void TestMappingsPage::tabShowsEveryControl() {
    QVERIFY(open());
    ui_->scrollToEnd();
    ui_->tab()->forceActiveFocus();
    constexpr int maxStops = 50;
    int stops = 0;
    for (; stops < maxStops && !ui_->listHasFocus(); ++stops) {
        ui_->key(Qt::Key_Tab);
        ui_->settle();
        const QQuickItem *focused = ui_->window()->activeFocusItem();
        QVERIFY(focused);
        if (ui_->header()->isAncestorOf(focused)) {
            QVERIFY2(ui_->isFullyVisible(focused),
                     focused->metaObject()->className());
        }
    }
    QVERIFY(stops > 1);
    QVERIFY(ui_->listHasFocus());
    QTRY_VERIFY(ui_->isFullyVisible(ui_->row(ui_->keyAt(ui_->currentRow()))));
}

void TestMappingsPage::arrowKeysKeepRowVisible() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("a", ui_->height() / 2));
    ui_->click(EditorUi::freeSpot(ui_->row("a")));
    QTRY_VERIFY(ui_->listHasFocus());
    for (int row = 1; row < ui_->count(); ++row) {
        ui_->key(Qt::Key_Down);
        QCOMPARE(ui_->currentRow(), row);
        QTRY_VERIFY(ui_->isFullyVisible(ui_->row(ui_->keyAt(row))));
    }
    // The last row is the end.
    ui_->key(Qt::Key_Down);
    QCOMPARE(ui_->currentRow(), ui_->count() - 1);
}

void TestMappingsPage::arrowKeyJumpsFromTopToFarRow_data() {
    QTest::addColumn<bool>("mixedHeights");
    QTest::newRow("even heights") << false;
    QTest::newRow("mixed heights") << true;
}

// The list keeps to the top while its start moves. That must not undo a jump
// away from the top.
void TestMappingsPage::arrowKeyJumpsFromTopToFarRow() {
    QFETCH(bool, mixedHeights);
    if (mixedHeights) {
        writeFile("mappings.txt", mixedRows());
    }
    QVERIFY(open());
    const QStringList keys = {"k", "C", "Y"};
    for (const QString &key : keys) {
        QVERIFY(ui_->scrollRowTo(key, ui_->height() / 2));
        ui_->click(EditorUi::freeSpot(ui_->row(key)));
        QTRY_COMPARE(ui_->currentRow(), ui_->indexOf(key));
        QTRY_VERIFY(ui_->listHasFocus());
        ui_->scrollToTop();
        QVERIFY(qAbs(ui_->top(ui_->header())) < 1);
        ui_->key(Qt::Key_Down);
        ui_->settle();
        const QString current = ui_->keyAt(ui_->currentRow());
        QCOMPARE(ui_->currentRow(), ui_->indexOf(key) + 1);
        QVERIFY2(ui_->isFullyVisible(ui_->row(current)), qPrintable(current));
    }
}

void TestMappingsPage::altArrowMovesRow() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("e", ui_->height() / 2));
    ui_->click(EditorUi::freeSpot(ui_->row("e")));
    QTRY_VERIFY(ui_->listHasFocus());
    const int start = ui_->indexOf("e");
    ui_->key(Qt::Key_Down, Qt::AltModifier);
    QCOMPARE(ui_->indexOf("e"), start + 1);
    QCOMPARE(ui_->currentRow(), start + 1);
    ui_->key(Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(ui_->indexOf("e"), start);
    QCOMPARE(ui_->currentRow(), start);
}

void TestMappingsPage::editingKeepsPosition_data() {
    QTest::addColumn<Qt::Key>("key");
    QTest::newRow("Tab") << Qt::Key_Tab;
    QTest::newRow("Down") << Qt::Key_Down;
}

void TestMappingsPage::editingKeepsPosition() {
    QFETCH(Qt::Key, key);
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("a", ui_->height() / 2));
    ui_->click(EditorUi::freeSpot(ui_->row("a")));
    QTRY_COMPARE(ui_->currentRow(), 0);
    QVERIFY(ui_->scrollRowTo("K", ui_->height() / 2));
    QVERIFY(QMetaObject::invokeMethod(ui_->row("K"), "startEdit"));
    QTRY_COMPARE(ui_->editingRow(), ui_->indexOf("K"));
    ui_->settle();
    const qreal before = ui_->scrollY();
    ui_->key(key);
    ui_->settle();
    QCOMPARE(ui_->scrollY(), before);
    QVERIFY(ui_->isFullyVisible(ui_->row("K")));
}

void TestMappingsPage::deleteWorksOnFarRow() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("d", ui_->height() / 2));
    ui_->click(EditorUi::freeSpot(ui_->row("d")));
    QTRY_VERIFY(ui_->listHasFocus());
    const int row = ui_->currentRow();
    ui_->scrollToEnd();
    QVERIFY(!ui_->row("d"));

    ui_->key(Qt::Key_Delete);
    // The confirm dialog takes the focus from the list.
    QTRY_VERIFY(!ui_->listHasFocus());
    ui_->key(Qt::Key_Return);
    QTRY_COMPARE(ui_->indexOf("d"), -1);

    // The list keys still work on the row that moved up.
    QTRY_VERIFY(ui_->listHasFocus());
    QCOMPARE(ui_->currentRow(), row);
    ui_->key(Qt::Key_F2);
    QTRY_COMPARE(ui_->editingRow(), row);
    ui_->key(Qt::Key_Escape);
    QTRY_COMPARE(ui_->editingRow(), -1);
}

void TestMappingsPage::addShortcutFocusesKeyField() {
    QVERIFY(open());
    ui_->scrollToEnd();
    ui_->key(Qt::Key_N, Qt::ControlModifier);
    QTRY_VERIFY(ui_->addField(0)->hasActiveFocus());
    ui_->settle();
    QVERIFY(ui_->isFullyVisible(ui_->addField(0)));
}

void TestMappingsPage::addingKeepsFocusInKeyField() {
    writeSecondProfile({});
    QVERIFY(open());
    ui_->key(Qt::Key_PageDown, Qt::ControlModifier);
    QTRY_COMPARE(ui_->count(), 0);
    ui_->key(Qt::Key_N, Qt::ControlModifier);
    QTRY_VERIFY(ui_->addField(0)->hasActiveFocus());
    const QStringList keys = {"x", "y", "z"};
    for (const QString &key : keys) {
        ui_->type(key);
        ui_->key(Qt::Key_Tab);
        ui_->type("q");
        ui_->key(Qt::Key_Return);
        QTRY_VERIFY(ui_->indexOf(key) >= 0);
        ui_->settle();
        QVERIFY(ui_->addField(0)->hasActiveFocus());
    }
    QCOMPARE(ui_->count(), keys.size());
}

void TestMappingsPage::profileSwitchKeepsTyping() {
    writeSecondProfile({"a=1", "b=2"});
    QVERIFY(open());
    ui_->key(Qt::Key_N, Qt::ControlModifier);
    QTRY_VERIFY(ui_->addField(0)->hasActiveFocus());
    ui_->key(Qt::Key_PageDown, Qt::ControlModifier);
    QTRY_COMPARE(ui_->count(), 2);
    ui_->settle();
    QVERIFY(ui_->addField(0)->hasActiveFocus());
    QCOMPARE(ui_->editingRow(), -1);
}

void TestMappingsPage::shorterProfileKeepsListKeys() {
    writeSecondProfile({"a=1", "b=2"});
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("K", ui_->height() / 2));
    ui_->click(EditorUi::freeSpot(ui_->row("K")));
    QTRY_VERIFY(ui_->listHasFocus());
    ui_->key(Qt::Key_PageDown, Qt::ControlModifier);
    QTRY_COMPARE(ui_->count(), 2);
    ui_->settle();
    QCOMPARE(ui_->currentRow(), 1);
    ui_->key(Qt::Key_Up);
    QCOMPARE(ui_->currentRow(), 0);
}

// --- Dragging rows ---

void TestMappingsPage::pressedHandleAtEdgeDoesNotScroll_data() {
    addEdgeRows();
}

void TestMappingsPage::pressedHandleAtEdgeDoesNotScroll() {
    QFETCH(bool, top);
    QVERIFY(open());
    const qreal inZone = ui_->edgeZone() / 2;
    QVERIFY(ui_->scrollRowTo("K", top ? inZone : ui_->height() - inZone));
    const qreal before = ui_->scrollY();
    const QStringList order = ui_->keys();
    ui_->press(EditorUi::centre(EditorUi::handle(ui_->row("K"))));
    ui_->waitForAutoScroll();
    ui_->release();
    QCOMPARE(ui_->scrollY(), before);
    QCOMPARE(ui_->keys(), order);
}

void TestMappingsPage::handleDragReordersRows() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("k", ui_->height() / 2));
    const int start = ui_->indexOf("k");
    const int distance =
        qRound(ui_->middle(ui_->row("m")) - ui_->middle(ui_->row("k")));
    ui_->press(EditorUi::centre(EditorUi::handle(ui_->row("k"))));
    ui_->moveBy(0, distance);
    QTRY_COMPARE(ui_->indexOf("k"), start + 2);
    ui_->release();
    QTRY_COMPARE(ui_->draggedRow(), -1);
    QCOMPARE(ui_->indexOf("l"), start);
}

void TestMappingsPage::rowHeldBeyondEdgeReachesEnd_data() {
    QTest::addColumn<bool>("top");
    QTest::addColumn<bool>("mixedHeights");
    QTest::newRow("top") << true << false;
    QTest::newRow("bottom") << false << false;
    QTest::newRow("top, mixed heights") << true << true;
    QTest::newRow("bottom, mixed heights") << false << true;
}

void TestMappingsPage::rowHeldBeyondEdgeReachesEnd() {
    QFETCH(bool, top);
    QFETCH(bool, mixedHeights);
    if (mixedHeights) {
        writeFile("mappings.txt", mixedRows());
    }
    QVERIFY(open());
    const QString key = top ? "Y" : "c";
    const int end = top ? 0 : ui_->count() - 1;
    QVERIFY(ui_->scrollRowTo(key, ui_->height() / 2));
    const QPoint start = EditorUi::centre(EditorUi::handle(ui_->row(key)));
    ui_->press(start);
    const qreal beyond = ui_->edgeZone();
    ui_->moveTo(
        QPoint(start.x(), ui_->sceneY(top ? -beyond : ui_->height() + beyond)));

    int last = ui_->indexOf(key);
    int jumpsBack = 0;
    for (int waited = 0; last != end && waited < kWaitMs; waited += kPollMs) {
        QTest::qWait(kPollMs);
        const int now = ui_->indexOf(key);
        jumpsBack += (top ? now > last : now < last) ? 1 : 0;
        last = now;
    }
    // At the end the page rests: at the first row, not at the cards above it.
    ui_->settle();
    const qreal overshoot = ui_->number("firstRowY") - ui_->scrollY();
    ui_->release();
    QCOMPARE(last, end);
    QCOMPARE(jumpsBack, 0);
    QVERIFY(!top || qAbs(overshoot) < 1);
}

// --- Dragging chips ---

void TestMappingsPage::chipReordersWithinRow() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("k", ui_->height() / 2));
    const qreal before = ui_->scrollY();
    ui_->press(EditorUi::grabPoint(ui_->chip("k", "k1")));
    ui_->moveTo(EditorUi::centre(ui_->chip("k", "k2")));
    ui_->release();
    QTRY_COMPARE(ui_->variants("k"), QStringList({"k2", "k1"}));
    ui_->settle();
    QCOMPARE(ui_->scrollY(), before);
}

void TestMappingsPage::chipMovesToOtherRow() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("k", ui_->height() / 2));
    const qreal before = ui_->scrollY();
    ui_->press(EditorUi::grabPoint(ui_->chip("k", "k1")));
    ui_->moveTo(EditorUi::freeSpot(ui_->row("m")));
    ui_->release();
    QTRY_COMPARE(ui_->variants("m"), QStringList({"m1", "m2", "k1"}));
    QCOMPARE(ui_->variants("k"), QStringList("k2"));
    ui_->settle();
    QCOMPARE(ui_->scrollY(), before);
}

void TestMappingsPage::chipMovesToFarRow() {
    QVERIFY(open());
    QVERIFY(ui_->scrollRowTo("c", ui_->height() / 2));
    const qreal before = ui_->scrollY();
    const QPoint start = EditorUi::grabPoint(ui_->chip("c", "c1"));
    ui_->press(start);
    ui_->moveTo(QPoint(start.x(), ui_->sceneY(ui_->height())));
    // Until the source row is far out of view.
    QTRY_VERIFY_WITH_TIMEOUT(ui_->scrollY() > before + 2 * ui_->height(),
                             kWaitMs);
    ui_->release();
    QTRY_COMPARE(ui_->variants("c"), QStringList("c2"));
    int target = -1;
    for (int row = 0; row < ui_->count(); ++row) {
        if (ui_->variants(ui_->keyAt(row)).contains("c1")) {
            target = row;
        }
    }
    QVERIFY(target > ui_->indexOf("c") + 2);
}

void TestMappingsPage::sidewaysChipDragDoesNotScroll_data() { addEdgeRows(); }

void TestMappingsPage::sidewaysChipDragDoesNotScroll() {
    QFETCH(bool, top);
    QVERIFY(open());
    const qreal zone = ui_->edgeZone();
    QVERIFY(ui_->scrollRowTo("K", top ? zone / 2 : ui_->height() - zone / 2));
    const qreal before = ui_->scrollY();
    ui_->press(EditorUi::grabPoint(ui_->chip("K", "K1")));
    // A hand never moves exactly sideways: drift towards the edge.
    const int drift = qRound(zone * 0.7);
    ui_->moveBy(qRound(ui_->list()->width() / 3), top ? -drift : drift);
    QVERIFY(ui_->draggedChip());
    ui_->waitForAutoScroll();
    QCOMPARE(ui_->scrollY(), before);
    ui_->release();
}

void TestMappingsPage::chipPulledTowardsEdgeScrolls_data() { addEdgeRows(); }

void TestMappingsPage::chipPulledTowardsEdgeScrolls() {
    QFETCH(bool, top);
    QVERIFY(open());
    const qreal zone = ui_->edgeZone();
    QVERIFY(ui_->scrollRowTo("K", top ? zone / 2 : ui_->height() - zone / 2));
    const qreal before = ui_->scrollY();
    ui_->press(EditorUi::grabPoint(ui_->chip("K", "K1")));
    const int pull = qRound(zone * 2);
    ui_->moveBy(0, top ? -pull : pull);
    QTRY_VERIFY(top ? ui_->scrollY() < before - zone
                    : ui_->scrollY() > before + zone);
    ui_->release();
}

void TestMappingsPage::chipDroppedBetweenRowsLands_data() {
    QTest::addColumn<bool>("merged");
    QTest::newRow("normal profile") << false;
    QTest::newRow("merged profile") << true;
}

void TestMappingsPage::chipDroppedBetweenRowsLands() {
    QFETCH(bool, merged);
    if (merged) {
        writeMergedProfile();
    }
    QVERIFY(open());
    // Every pixel around the gap between "h" and "i", each time with a chip of
    // another row.
    const QStringList sources = {"b", "c", "d", "e", "f"};
    const int reach = static_cast<int>(sources.size() / 2);
    for (int offset = -reach; offset <= reach; ++offset) {
        const QString &source = sources[offset + reach];
        const QString variant = source + "1";
        QVERIFY(ui_->scrollRowTo("g", ui_->height() / 2));
        QVERIFY(ui_->chip(source, variant));
        const qreal edge = ui_->bottom(ui_->row("h"));
        ui_->press(EditorUi::grabPoint(ui_->chip(source, variant)));
        ui_->moveBy(qRound(ui_->list()->width() / 3),
                    qRound(edge - ui_->middle(ui_->row(source))));
        QVERIFY(ui_->draggedChip());
        // The chip trails the pointer a little, so correct pixel by pixel.
        const auto missing = [&] {
            return qRound(edge + offset - ui_->middle(ui_->draggedChip()));
        };
        for (int i = 0; missing() != 0 && i < ui_->height(); ++i) {
            ui_->moveBy(0, missing() > 0 ? 1 : -1);
        }
        QCOMPARE(missing(), 0);
        ui_->release();
        QTRY_VERIFY2(!ui_->variants(source).contains(variant),
                     qPrintable(QString("offset %1").arg(offset)));
        QVERIFY(ui_->variants("h").contains(variant) !=
                ui_->variants("i").contains(variant));
        ui_->settle();
    }
}

int main(int argc, char **argv) {
    TempXdgConfigHome tempdir("testmappingspage");
    g_tempdir = &tempdir;
    qputenv("HOME", homePath("").toUtf8());
    qputenv("XDG_CACHE_HOME", homePath("cache").toUtf8());
    qputenv("XDG_DATA_HOME", homePath("data").toUtf8());
    qputenv("XDG_RUNTIME_DIR", homePath("run").toUtf8());
    // Invalid instead of unset: without a value the default socket is used.
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_IM_MODULE", "none");
    qunsetenv("QT_IM_MODULES");
    qunsetenv("XDG_CURRENT_DESKTOP");

    QGuiApplication app(argc, argv);
    // Set up from the editor's point of view, so it opens no setup dialog.
    // Only now, or Qt would load the fcitx input context.
    qputenv("QT_IM_MODULE", "fcitx");
    qputenv("GTK_IM_MODULE", "fcitx");
    qputenv("XMODIFIERS", "@im=fcitx");

    g_defaultHandler = qInstallMessageHandler(collectQmlErrors);
    TestMappingsPage test;
    const int result = QTest::qExec(&test, argc, argv);
    g_tempdir = nullptr;
    return result;
}

#include "testmappingspage.moc"
