import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import SchnelleUmlaute

Item {
    id: root

    property var mappingsModel: null
    property var settingsModel: null
    property var profilesModel: null
    property var mergeModel: null
    signal requestSnackbar(string message, color c)
    signal requestUndoSnackbar(string message, var callback)

    // Shared label column width for the cycle-shortcut rows.
    readonly property int cycleLabelWidth: 100

    // Surface model-side validation errors (e.g. a duplicate shortcut) as a
    // snackbar. A null target is a harmless no-op until profilesModel is set.
    Connections {
        target: root.profilesModel
        function onErrorOccurred(message) {
            root.requestSnackbar(message, Theme.error);
        }
    }

    // Same for the mappings model, e.g. a cross-row chip move refused because
    // the target mapping already has that variant.
    Connections {
        target: root.mappingsModel
        function onErrorOccurred(message) {
            root.requestSnackbar(message, Theme.error);
        }
        // A non-blocking hint (e.g. a duplicate variant was dropped in): shown
        // in the warning colour, matching the row's warning border.
        function onVariantWarning(message) {
            root.requestSnackbar(message, Theme.warning);
        }
    }

    ScrollPage {
        id: scroll
        anchors.fill: parent

        // Keep ListView as the sole child of ScrollPage so ScrollView adopts
        // it directly as contentItem instead of wrapping it in a Flickable.
        ListView {
            id: listView
            // Set by a chip while it is being dragged, so every mapping row
            // can clear its drop-target highlight the moment the drag ends
            // (see MappingRow.dropTarget).
            property bool chipDragging: false
            property Item draggedChip: null
            onDraggedChipChanged: {
                if (listView.draggedChip)
                    listView.beginDragScroll(
                        listView.chipCenterY(listView.draggedChip),
                        listView.dragScrollMargin);
            }
            readonly property int draggedRowIndex:
                rowDragArea.dragStarted ? rowDragArea.pendingRowIndex : -1
            readonly property int activeDragRowIndex: rowDragArea.pendingRowIndex
            property real draggedRowHeight: 0
            property real rowDragViewY: -1
            readonly property int dragScrollMargin: 40
            readonly property int dragScrollStep: 12
            readonly property int dragScrollIntervalMs: 16
            // Auto-scroll in one direction is armed once the drag has moved
            // that way by dragScrollArmDistance, so a drag that merely starts
            // next to an edge does not scroll. It stays armed until the drag
            // ends. Chips need a longer way than rows, because they are also
            // dragged sideways and drift up or down on the way.
            property real dragScrollArmDistance: 0
            property real dragScrollMinY: 0
            property real dragScrollMaxY: 0
            property bool dragScrollUpArmed: false
            property bool dragScrollDownArmed: false
            // Top of the first mapping row, right below the header cards.
            readonly property real firstRowY: listView.headerItem
                ? listView.headerItem.y + listView.headerItem.height
                : listView.originY
            readonly property bool listHasFocus: listFocusTarget.activeFocus
            readonly property int revealSettleIntervalMs: 20
            readonly property int revealRetryCount: 4
            readonly property int revealFarAwayViews: 2
            // Track the current row independently of ListView.currentIndex:
            // keeping currentIndex at -1 (and highlightFollowsCurrentItem
            // false) prevents ListView from auto-selecting row 0 or moving
            // active focus onto a delegate and stealing it from listFocusTarget
            // or AddMappingCard.
            property int currentRow: -1
            currentIndex: -1
            highlightFollowsCurrentItem: false
            // Stay at the top when the cards above the rows appear or change their
            // height. Newer Qt does that by itself; Qt 6.4 would open the page
            // below the cards, without any rows.
            property real _lastOriginY: 0
            onOriginYChanged: {
                if (listView.contentY === listView._lastOriginY)
                    Qt.callLater(listView.positionViewAtBeginning);
                listView._lastOriginY = listView.originY;
            }
            property int _revealSeq: 0
            property int _revealIndex: -1
            property int _revealRetries: 0

            function maxScrollY() {
                return listView.originY
                    + Math.max(0, listView.contentHeight - listView.height);
            }

            function rowOutOfView(item) {
                return !item
                    || item.y < listView.contentY
                    || item.y + item.height
                       > listView.contentY + listView.height;
            }

            function rowFarAway(item) {
                return !item
                    || item.y + item.height
                       < listView.contentY - listView.height
                    || item.y
                       > listView.contentY
                         + listView.height * listView.revealFarAwayViews;
            }

            function focusList(keyboardMode) {
                listView.keyboardActive = keyboardMode;
                listFocusTarget.forceActiveFocus();
            }

            Timer {
                id: revealSettleTimer
                interval: listView.revealSettleIntervalMs
                repeat: false
                onTriggered: listView._finishReveal(listView._revealSeq)
            }

            onMovementStarted: revealSettleTimer.stop()

            function _finishReveal(seq) {
                if (seq !== listView._revealSeq)
                    return;
                const index = listView._revealIndex;
                if (index < 0 || index >= listView.count)
                    return;
                const item = listView.itemAtIndex(index);
                if (!item)
                    listView.positionViewAtIndex(index, ListView.Beginning);
                else if (listView.rowOutOfView(item))
                    listView.ensureItemVisible(item, 0);
                // Keep retrying for the remaining ticks even when the row is
                // currently visible: without a ListView currentItem, mixed-height
                // rows settling above it can still push it out of view.
                if (listView._revealRetries > 0) {
                    listView._revealRetries -= 1;
                    revealSettleTimer.restart();
                }
            }

            function ensureRowVisible(index, deferred) {
                const seq = ++listView._revealSeq;
                revealSettleTimer.stop();
                listView._revealIndex = index;
                listView._revealRetries = 0;
                const reveal = () => {
                    if (seq !== listView._revealSeq
                        || index < 0 || index >= listView.count)
                        return;
                    const before = listView.itemAtIndex(index);
                    const farAway = listView.rowFarAway(before);
                    listView.positionViewAtIndex(
                        index,
                        farAway ? ListView.Beginning : ListView.Contain);
                    const item = listView.itemAtIndex(index);
                    const outOfView = listView.rowOutOfView(item);
                    if (farAway || outOfView) {
                        listView._revealRetries = listView.revealRetryCount;
                        revealSettleTimer.restart();
                    }
                };
                if (deferred)
                    Qt.callLater(reveal);
                else
                    reveal();
            }

            function itemInHeader(item) {
                if (!listView.headerItem)
                    return false;
                let p = item;
                while (p) {
                    if (p === listView.headerItem)
                        return true;
                    p = p.parent;
                }
                return false;
            }

            function ensureItemVisible(item, margin) {
                if (!item)
                    return;
                const top = item.mapToItem(listView.contentItem, 0, 0).y
                            - margin;
                const bottom = top + item.height + margin * 2;
                const maxY = listView.maxScrollY();
                if (top < listView.contentY)
                    listView.contentY = Math.max(listView.originY, top);
                else if (bottom > listView.contentY + listView.height)
                    listView.contentY = Math.min(maxY,
                                                 bottom - listView.height);
            }

            function chipCenterY(chip) {
                return chip.mapToItem(listView, chip.width / 2,
                                      chip.height / 2).y;
            }

            function beginDragScroll(viewportY, armDistance) {
                listView.dragScrollArmDistance = armDistance;
                listView.dragScrollMinY = viewportY;
                listView.dragScrollMaxY = viewportY;
                listView.dragScrollUpArmed = false;
                listView.dragScrollDownArmed = false;
            }

            function nextDragScrollY(viewportY) {
                if (listView.dragScrollUpArmed
                    && viewportY < listView.dragScrollMargin)
                    // Stop at the first row: the header has no drop target.
                    // Never scroll down if the header is already in view.
                    return Math.min(listView.contentY,
                                    Math.max(listView.firstRowY,
                                             listView.contentY
                                                 - listView.dragScrollStep));
                if (listView.dragScrollDownArmed
                    && viewportY > listView.height - listView.dragScrollMargin)
                    return Math.min(listView.maxScrollY(),
                                    listView.contentY
                                        + listView.dragScrollStep);
                return listView.contentY;
            }

            // One auto-scroll step for a chip or row drag at viewportY.
            // Returns whether the page moved.
            function dragScrollStepAt(viewportY) {
                listView.dragScrollMinY =
                    Math.min(listView.dragScrollMinY, viewportY);
                listView.dragScrollMaxY =
                    Math.max(listView.dragScrollMaxY, viewportY);
                if (listView.dragScrollMaxY - viewportY
                    >= listView.dragScrollArmDistance)
                    listView.dragScrollUpArmed = true;
                if (viewportY - listView.dragScrollMinY
                    >= listView.dragScrollArmDistance)
                    listView.dragScrollDownArmed = true;
                const next = listView.nextDragScrollY(viewportY);
                if (next === listView.contentY)
                    return false;
                listView.contentY = next;
                return true;
            }

            function updateRowDragTarget(viewYInViewport) {
                const from = listView.draggedRowIndex;
                if (from < 0 || !root.mappingsModel || listView.count <= 1)
                    return;
                // Beyond an edge, use the row at that edge: moving the dragged
                // row out of view makes ListView shift its rows and the drag
                // jump back and forth.
                const visibleY = Math.max(
                    0, Math.min(listView.height - 1, viewYInViewport));
                const contentPos = listView.mapToItem(
                    listView.contentItem, listView.width / 2, visibleY);
                const pointerY = contentPos.y;
                const draggedItem = listView.itemAtIndex(from);
                if (draggedItem && draggedItem.height > 0)
                    listView.draggedRowHeight = draggedItem.height;
                const draggedH = listView.draggedRowHeight;
                if (draggedH <= 0)
                    return;

                let target = listView.indexAt(contentPos.x, pointerY);
                if (target < 0) {
                    const footerTop = listView.footerItem
                        ? listView.footerItem.y
                        : (listView.originY + listView.contentHeight);
                    if (pointerY < listView.firstRowY)
                        target = 0;
                    else if (pointerY >= footerTop)
                        target = listView.count - 1;
                    else
                        return;
                }
                if (target === from)
                    return;

                const targetItem = listView.itemAtIndex(target);
                if (targetItem) {
                    if (target > from) {
                        // After moving down, the dragged row sits at
                        // [targetBottom - draggedH, targetBottom]. Wait until
                        // pointerY enters that range so short-over-tall drags
                        // never oscillate.
                        if (pointerY < targetItem.y + targetItem.height - draggedH)
                            target = target - 1;
                    } else {
                        // After moving up, the dragged row sits at
                        // [targetTop, targetTop + draggedH].
                        if (pointerY > targetItem.y + draggedH)
                            target = target + 1;
                    }
                }
                if (target === from)
                    return;

                root.mappingsModel.moveMapping(from, target);
                rowDragArea.pendingRowIndex = target;
            }

            clip: true
            spacing: Theme.spacingXxs
            // Keep about one viewport of delegates realized above and below, so a
            // row that rows settling above it push just out of view stays alive
            // and the reveal settle loop can scroll it back with
            // ensureItemVisible instead of re-estimating via positionViewAtIndex.
            // Still virtualized.
            cacheBuffer: Math.max(0, Math.round(listView.height))
            model: root.mappingsModel
            boundsBehavior: Flickable.StopAtBounds

            // Attach header and footer after completion: when assigned inline
            // inside ScrollView, ListView::componentComplete() creates the
            // header while ScrollView reacts to contentChildrenChange() ->
            // resizeContent() -> geometryChange(), re-entering
            // QQmlComponent::beginCreate() and logging a warning.
            Component.onCompleted: {
                listView.header = headerComp;
                listView.footer = footerComp;
            }

            // Smoothly auto-scroll when a dragged chip or row handle enters the
            // top or bottom viewport edge zone so distant off-screen rows
            // become targets.
            Timer {
                id: dragScrollTimer
                interval: listView.dragScrollIntervalMs
                repeat: true
                running: (listView.chipDragging && listView.draggedChip !== null)
                         || listView.draggedRowIndex >= 0
                onTriggered: {
                    if (listView.chipDragging && listView.draggedChip !== null) {
                        const chip = listView.draggedChip;
                        if (listView.dragScrollStepAt(
                                listView.chipCenterY(chip))) {
                            // Re-evaluate DropArea hit-testing under the
                            // stationary dragged chip after scrolling.
                            chip.y += 1;
                            chip.y -= 1;
                        }
                    } else if (listView.draggedRowIndex >= 0) {
                        const y = listView.rowDragViewY;
                        if (listView.dragScrollStepAt(y))
                            listView.updateRowDragTarget(y);
                    }
                }
            }

            // Rounded card frame behind the virtualized mapping delegates.
            // Parented to contentItem so it scrolls with the rows while
            // keeping ListView fully virtualized.
            Rectangle {
                id: listCardBg
                parent: listView.contentItem
                z: -1
                visible: listView.count > 0
                x: Theme.spacingLg
                width: scroll.contentWidth - Theme.spacingLg * 2
                readonly property real topY:
                    listView.firstRowY - Theme.spacingSm
                readonly property real bottomY:
                    listView.originY + listView.contentHeight - Theme.spacingLg
                y: topY
                height: Math.max(0, bottomY - topY)
                color: Theme.surface
                radius: Theme.radiusLg
                border.color: Theme.border
                border.width: 1
            }

            Component {
                id: headerComp
                Item {
                    id: headerRoot
                    readonly property alias addCard: addCard
                    width: scroll.contentWidth
                    // Gap between the last top card and the mapping rows (plus
                    // the top inner card padding when rows are present).
                    readonly property int bottomGap:
                        Theme.spacingMd
                        + (listView.count > 0 ? Theme.spacingSm : 0)
                    height: headerLayout.implicitHeight
                            + Theme.spacingLg
                            + bottomGap

                    // Stop unhandled Up/Down keys from header controls (e.g.
                    // AddMappingCard's single-line fields) from bubbling up to
                    // ScrollView and scrolling the viewport by 10% of
                    // contentHeight while the user is typing.
                    Keys.onPressed: (event) => {
                        if (event.key === Qt.Key_Up
                            || event.key === Qt.Key_Down)
                            event.accepted = true;
                    }

                    ColumnLayout {
                        id: headerLayout
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.topMargin: Theme.spacingLg
                        anchors.leftMargin: Theme.spacingLg
                        anchors.rightMargin: Theme.spacingLg
                        spacing: Theme.spacingMd

                        // Profile section: one dropdown to pick the edit target,
                        // create new (empty) profiles, set the active one (star),
                        // rename and delete.
                        SettingsCard {
                            id: profileCard
                            titleText: qsTr("Profile")

                            // Profile dropdown fills the row; the library is a
                            // compact button to its right, opening its own
                            // (wider) standalone menu so neither popup crowds
                            // the other.
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.spacingMd

                                ProfileSelector {
                                    Layout.fillWidth: true
                                    profilesModel: root.profilesModel
                                    mappingsModel: root.mappingsModel
                                    mergeModel: root.mergeModel
                                    onRequestSnackbar: (msg, c) =>
                                        root.requestSnackbar(msg, c)
                                    onRequestDelete: (index, name) => {
                                        profileConfirm.messageText = qsTr(
                                            "Delete the profile “%1”? Its mappings file is removed."
                                        ).arg(name);
                                        profileConfirm.onConfirmed = () => {
                                            if (root.profilesModel.removeProfile(index))
                                                root.requestSnackbar(
                                                    qsTr("Profile deleted"),
                                                    Theme.textMuted);
                                        };
                                        profileConfirm.open();
                                    }
                                }

                                LibrarySelector {
                                    Layout.alignment: Qt.AlignTop
                                    profilesModel: root.profilesModel
                                    onRequestSnackbar: (msg, c) =>
                                        root.requestSnackbar(msg, c)
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                color: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                text: {
                                    if (!root.profilesModel || !root.mappingsModel)
                                        return "";
                                    root.profilesModel.revision; // refresh on active/edit change
                                    return root.profilesModel.fileForRow(
                                               root.profilesModel.activeRow())
                                               === root.mappingsModel.profileFile
                                        ? qsTr("Editing the active profile: changes apply while typing as soon as you save.")
                                        : qsTr("Editing a profile that is not active: changes are saved but take effect once you make it active (checkmark).");
                                }
                            }

                            // Global cycle shortcuts: step through the favorites
                            // (★), or all profiles if none are favorited.
                            CycleShortcutRow {
                                Layout.topMargin: Theme.spacingXs
                                labelText: qsTr("Cycle next")
                                labelWidth: root.cycleLabelWidth
                                shortcut: root.profilesModel
                                    ? root.profilesModel.cycleNext : ""
                                description: qsTr("to the next favorite profile (or any, if none)")
                                onCaptured: (combo) => {
                                    if (root.profilesModel)
                                        root.profilesModel.cycleNext = combo;
                                }
                            }
                            CycleShortcutRow {
                                labelText: qsTr("Cycle previous")
                                labelWidth: root.cycleLabelWidth
                                shortcut: root.profilesModel
                                    ? root.profilesModel.cyclePrev : ""
                                description: qsTr("to the previous favorite profile")
                                onCaptured: (combo) => {
                                    if (root.profilesModel)
                                        root.profilesModel.cyclePrev = combo;
                                }
                            }
                        }

                        // Its own section so the frequency sort is cleanly
                        // delineated. Same LabeledSwitch as every other toggle,
                        // and the chips below reorder live when it is on so the
                        // effect is visible while editing.
                        SettingsCard {
                            id: variantOrderCard
                            titleText: qsTr("Variant order")

                            LabeledSwitch {
                                Layout.fillWidth: true
                                labelText: qsTr("Sort variants by usage frequency")
                                tooltipText: qsTr("Most-used variant first when cycling; your stored order returns when off.")
                                checked: root.settingsModel
                                    ? root.settingsModel.sortByFrequency : false
                                onToggled: (v) => {
                                    if (root.settingsModel)
                                        root.settingsModel.sortByFrequency = v;
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                Layout.topMargin: Theme.spacingXs
                                wrapMode: Text.WordWrap
                                color: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                text: qsTr("The chips below reorder live to show the effect. Non-destructive: your manual order returns when off, and manual reordering is locked while it is on.")
                            }

                            Button {
                                id: resetUsageBtn
                                Layout.topMargin: Theme.spacingSm
                                Layout.alignment: Qt.AlignLeft
                                focusPolicy: Qt.TabFocus
                                enabled: root.mappingsModel
                                    ? root.mappingsModel.hasUsageData : false
                                text: qsTr("Reset usage data")
                                implicitHeight: Theme.controlHeight
                                leftPadding: Theme.spacingMd
                                rightPadding: Theme.spacingMd
                                contentItem: Text {
                                    text: resetUsageBtn.text
                                    color: resetUsageBtn.enabled
                                        ? Theme.text : Theme.textMuted
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontBody
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                                background: Rectangle {
                                    radius: Theme.radiusSm
                                    color: resetUsageBtn.enabled
                                           && resetUsageBtn.hovered
                                        ? Theme.surfaceHover : "transparent"
                                    border.color: resetUsageBtn.enabled
                                        ? Theme.border : Theme.surfaceHover
                                    border.width: 1
                                    Behavior on color {
                                        ColorAnimation { duration: Theme.animShort }
                                    }
                                }
                                onClicked: {
                                    usageResetConfirm.onConfirmed = () => {
                                        if (root.mappingsModel)
                                            root.mappingsModel.resetUsageCounts();
                                    };
                                    usageResetConfirm.open();
                                }
                                ThemedToolTip {
                                    hovered: resetUsageBtn.hovered
                                    text: qsTr("Clear the learned usage counts. The sort itself stays on; only the frequencies are forgotten.")
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                Layout.topMargin: Theme.spacingXs
                                wrapMode: Text.WordWrap
                                color: Theme.textMuted
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                                text: qsTr("Forgets the learned frequencies so the cycle order starts fresh. The sort setting itself is unchanged. This cannot be undone.")
                            }
                        }

                        AddMappingCard {
                            id: addCard
                            Layout.fillWidth: true
                            // Hidden in the composed merge view: a mapping is
                            // added to a specific source profile, not to the
                            // read-only composed result.
                            visible: !(root.mappingsModel
                                       && root.mappingsModel.composing)
                            modelRef: root.mappingsModel
                            settingsModel: root.settingsModel
                            onMappingAdded: (input, output) => {
                                if (root.mappingsModel.addMapping(input, output)) {
                                    root.requestSnackbar(qsTr("Mapping added"),
                                                         Theme.success);
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: footerComp
                Item {
                    width: scroll.contentWidth
                    height: (root.mappingsModel && root.mappingsModel.count > 0)
                        ? Theme.spacingSm + Theme.spacingLg
                        : emptyCard.implicitHeight + Theme.spacingLg

                    Rectangle {
                        id: emptyCard
                        visible: root.mappingsModel
                                 && root.mappingsModel.count === 0
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: Theme.spacingLg
                        anchors.rightMargin: Theme.spacingLg
                        implicitHeight: emptyState.implicitHeight
                                        + Theme.spacingXl * 2
                        height: implicitHeight
                        color: Theme.surface
                        radius: Theme.radiusLg
                        border.color: Theme.border
                        border.width: 1

                        EmptyState {
                            id: emptyState
                            anchors.centerIn: parent
                        }
                    }
                }
            }

            // Keyboard focus is owned by listFocusTarget (sibling after
            // ScrollPage) so controls inside headerItem never trigger list
            // highlights or bubble keys to the row shortcuts.
            activeFocusOnTab: false
            keyNavigationEnabled: false

            // Which input last drove the selection, so rows show exactly one
            // highlight (see MappingRow): true after any key press or Tab
            // focus here, flipped back to false by a row hover/click.
            property bool keyboardActive: false

            moveDisplaced: Transition {
                enabled: listView.draggedRowIndex < 0
                NumberAnimation { properties: "y"; duration: 180; easing.type: Easing.OutCubic }
            }
            move: Transition {
                enabled: listView.draggedRowIndex < 0
                NumberAnimation { properties: "y"; duration: 180; easing.type: Easing.OutCubic }
            }

            property int editingIndex: -1

            // editingIndex is keyed by row position, so it only means what
            // it says as long as the rows keep their positions. Anything
            // that renumbers them (a profile switch reloading the model, a
            // delete, a reorder) would otherwise leave the edit open on
            // whatever row inherited that index: the open editor jumps to a
            // different mapping and the text typed so far is silently
            // dropped. Close the edit instead, so the row it belonged to is
            // the only one it can ever have applied to.
            //
            // Insertions need no handler: addMapping always appends, which
            // cannot renumber a row above it.
            Connections {
                target: root.mappingsModel
                function onProfileFileChanged() {
                    listView.editingIndex = -1;
                    revealSettleTimer.stop();
                    rowDragArea.clearRowDrag();
                }
                function onRowsRemoved(parent, first, last) {
                    listView.editingIndex = -1;
                    rowDragArea.clearRowDrag();
                    const n = last - first + 1;
                    if (listView.currentRow > last)
                        listView.currentRow -= n;
                    else if (listView.currentRow >= first)
                        listView.currentRow = Math.min(
                            first, root.mappingsModel.count - 1);
                }
                function onRowsMoved(parent, start, end, destination, row) {
                    listView.editingIndex = -1;
                    const n = end - start + 1;
                    const c = listView.currentRow;
                    if (c >= start && c <= end)
                        listView.currentRow = c - start
                            + (row > end ? row - n : row);
                    else if (row > end && c > end && c < row)
                        listView.currentRow = c - n;
                    else if (row < start && c >= row && c < start)
                        listView.currentRow = c + n;
                }
                function onModelReset() {
                    listView.editingIndex = -1;
                    revealSettleTimer.stop();
                    rowDragArea.clearRowDrag();
                    // listView.count still holds the pre-reset value here;
                    // read count directly from the model.
                    if (listView.currentRow > root.mappingsModel.count - 1)
                        listView.currentRow = root.mappingsModel.count - 1;
                }
            }

            delegate: MappingRow {
                required property int index
                required property string input
                required property string output
                required property var composedVariants
                width: scroll.contentWidth
                horizontalInset: Theme.spacingLg + Theme.spacingSm
                rowIndex: index
                inputText: input
                outputText: output
                composedVariantList: composedVariants
                profilesModel: root.profilesModel
                modelRef: root.mappingsModel
                settingsModel: root.settingsModel
                // Guard index >= 0: during a model reset both index and
                // editingIndex are briefly -1, which must not open a row
                // editor and steal focus (e.g. on Ctrl+PgDn).
                editing: index >= 0 && listView.editingIndex === index
                onEditStartRequested: {
                    listView.currentRow = index;
                    listView.editingIndex = index;
                    listView.ensureRowVisible(index, true);
                }
                onEditEndRequested: {
                    listView.editingIndex = -1;
                    listView.focusList(listView.keyboardActive);
                }
                onRemoveRequested: {
                    confirmDialog.messageText = qsTr(
                        "Delete the mapping “%1” → “%2”?"
                    ).arg(inputText).arg(outputText);
                    confirmDialog.onConfirmed = () => {
                        root.mappingsModel.removeMapping(rowIndex);
                        root.requestSnackbar(
                            qsTr("Mapping deleted"), Theme.textMuted);
                    };
                    confirmDialog.open();
                }
                // Composed-view chip delete: it removes the variant from its
                // source profile (own base or an appended one), a profile
                // you may not be viewing, so confirm and name that profile.
                onComposedRemoveRequested: (cInput, cValue, cFile) => {
                    // Capture the page root: the model mutation below rebuilds
                    // the list and destroys this delegate, after which the
                    // delegate-scoped `root` id no longer resolves.
                    const page = root;
                    composedDeleteConfirm.messageText = qsTr(
                        "Delete “%1” from the profile “%2”? It is removed from that profile, not just from this merged view."
                    ).arg(cValue).arg(page.profileNameForFile(cFile));
                    composedDeleteConfirm.onConfirmed = () => {
                        if (page.mappingsModel.removeComposedVariant(
                                cInput, cValue, cFile))
                            page.requestSnackbar(
                                qsTr("Variant deleted"), Theme.textMuted);
                    };
                    composedDeleteConfirm.open();
                }
                // Composed-view chip reorder: persist the arrangement as a
                // manifest order override (the single writer is the manifest
                // owner; the composed view rebuilds on manifestChanged).
                onComposedReorderRequested: (cInput, cSeq) => {
                    // Defer the write: it rebuilds the list and destroys this
                    // delegate, which mid-drop would re-enter the drop and
                    // corrupt the model. callLater runs it once, after the
                    // drop finishes.
                    const merge = root.mergeModel;
                    if (merge)
                        Qt.callLater(() => merge.setOrderOverride(cInput,
                                                                  cSeq));
                }
                // Composed-view cross-row move: re-map the variant to another
                // key WITHIN its source profile (stays self-contained, no
                // intermixing between profiles), then note which profile.
                // Deferred for the same reason as the reorder above.
                onComposedCrossMoveRequested: (cFrom, cValue, cFile, cTo) => {
                    const page = root;
                    Qt.callLater(() => {
                        if (page.mappingsModel.moveComposedVariant(
                                cFrom, cValue, cFile, cTo))
                            page.requestSnackbar(
                                qsTr("Moved in “%1”").arg(
                                    page.profileNameForFile(cFile)),
                                Theme.textMuted);
                    });
                }
            }
        }
    }

    // Dedicated keyboard focus target for the mapping rows, kept outside
    // ScrollPage/ListView so headerItem controls (ProfileSelector,
    // variantOrderCard, AddMappingCard) never sit inside the same FocusScope
    // and never leak keys to list shortcuts.
    Item {
        id: listFocusTarget
        width: 0
        height: 0
        // Keep activeFocusOnTab true while focused so emptying the list
        // (e.g. Ctrl+PgDn to an empty profile) does not trigger Qt's warning.
        activeFocusOnTab: listView.count > 0 || activeFocus

        onActiveFocusChanged: {
            if (activeFocus && listView.count > 0
                && tabFocusTracker.lastFocusByTab) {
                listView.keyboardActive = true;
                if (listView.currentRow < 0)
                    listView.currentRow = 0;
                listView.ensureRowVisible(listView.currentRow, true);
            }
        }

        Keys.onPressed: (event) => {
            listView.keyboardActive = true;
            if (listView.editingIndex !== -1 || !root.mappingsModel
                || listView.count === 0)
                return;
            // Arrow navigation works in both normal and composed views.
            if (!(event.modifiers & Qt.AltModifier)
                && event.key === Qt.Key_Up) {
                if (listView.currentRow < 0)
                    listView.currentRow = 0;
                else if (listView.currentRow > 0)
                    listView.currentRow = listView.currentRow - 1;
                listView.ensureRowVisible(listView.currentRow, false);
                event.accepted = true;
                return;
            }
            if (!(event.modifiers & Qt.AltModifier)
                && event.key === Qt.Key_Down) {
                if (listView.currentRow < 0)
                    listView.currentRow = 0;
                else if (listView.currentRow < listView.count - 1)
                    listView.currentRow = listView.currentRow + 1;
                listView.ensureRowVisible(listView.currentRow, false);
                event.accepted = true;
                return;
            }
            // The composed view is read-only (stage one): its rows are
            // display-only projections, so the reorder/edit/delete keys
            // must not fire against entries_ indices.
            if (root.mappingsModel.composing)
                return;
            const i = listView.currentRow;
            if (i < 0)
                return;
            if ((event.modifiers & Qt.AltModifier)
                && event.key === Qt.Key_Up) {
                if (i > 0) {
                    const target = i - 1;
                    root.mappingsModel.moveMapping(i, target);
                    listView.currentRow = target;
                    listView.ensureRowVisible(listView.currentRow, true);
                }
                event.accepted = true;
            } else if ((event.modifiers & Qt.AltModifier)
                       && event.key === Qt.Key_Down) {
                if (i < root.mappingsModel.count - 1) {
                    const target = i + 1;
                    root.mappingsModel.moveMapping(i, target);
                    listView.currentRow = target;
                    listView.ensureRowVisible(listView.currentRow, true);
                }
                event.accepted = true;
            } else if (event.key === Qt.Key_Return
                       || event.key === Qt.Key_Enter
                       || event.key === Qt.Key_F2) {
                listView.editingIndex = i;
                listView.ensureRowVisible(i, true);
                event.accepted = true;
            } else if (event.key === Qt.Key_Delete) {
                listView.ensureRowVisible(i, false);
                const row = listView.itemAtIndex(i);
                if (row)
                    row.removeRequested();
                event.accepted = true;
            }
        }
    }

    // Switch to mouse mode only on genuine pointer movement. Compare
    // scenePosition rather than local position because rows scroll under this
    // page root: scenePosition stays constant while rows scroll under a still
    // cursor, so keyboard navigation keeps its highlight instead of jumping to
    // whatever row slid under it. Attached directly on root (not a sibling
    // Item over ScrollPage) so it never blocks row or chip hover.
    HoverHandler {
        property point lastPos: Qt.point(-1, -1)
        onPointChanged: {
            // Ignore the first point acquisition (sentinel -> real
            // position): a keyboard-opened list with the cursor already
            // resting over it must not be knocked into mouse mode. Only
            // genuine follow-up movement flips.
            if (lastPos.x >= 0
                && (point.scenePosition.x !== lastPos.x
                    || point.scenePosition.y !== lastPos.y))
                listView.keyboardActive = false;
            lastPos = point.scenePosition;
        }
    }

    // Owns row-handle dragging outside the ListView delegates so scrolling the
    // source row off-screen (and recycling its delegate) during a long upward
    // or downward drag never cancels the gesture. Leaves hoverEnabled false so
    // row and chip hover stay untouched, and resets cursorShape because a
    // MouseArea otherwise shows its own arrow cursor over everything below it.
    MouseArea {
        id: rowDragArea
        anchors.fill: scroll
        acceptedButtons: Qt.LeftButton
        hoverEnabled: false
        cursorShape: undefined
        preventStealing: pendingRowIndex >= 0

        property int pendingRowIndex: -1
        property bool dragStarted: false
        property real pressViewX: 0
        property real pressViewY: 0

        function clearRowDrag() {
            dragStarted = false;
            pendingRowIndex = -1;
            listView.draggedRowHeight = 0;
            listView.rowDragViewY = -1;
        }

        onPressed: (mouse) => {
            if (!root.mappingsModel || root.mappingsModel.composing) {
                mouse.accepted = false;
                return;
            }
            const viewPos = mapToItem(listView, mouse.x, mouse.y);
            const contentPos = mapToItem(listView.contentItem, mouse.x, mouse.y);
            const idx = listView.indexAt(contentPos.x, contentPos.y);
            if (idx < 0) {
                mouse.accepted = false;
                return;
            }
            const row = listView.itemAtIndex(idx);
            if (!row || !row.hitTestDragHandle(rowDragArea, mouse.x, mouse.y)) {
                mouse.accepted = false;
                return;
            }
            pressViewX = viewPos.x;
            pressViewY = viewPos.y;
            dragStarted = false;
            pendingRowIndex = idx;
            listView.draggedRowHeight = row.height;
        }

        onPositionChanged: (mouse) => {
            if (!pressed || pendingRowIndex < 0 || !root.mappingsModel)
                return;
            const viewPos = mapToItem(listView, mouse.x, mouse.y);
            if (!dragStarted) {
                const dx = viewPos.x - pressViewX;
                const dy = viewPos.y - pressViewY;
                const threshold = Qt.styleHints.startDragDistance;
                if (dx * dx + dy * dy < threshold * threshold)
                    return;
                listView.beginDragScroll(pressViewY, threshold);
                dragStarted = true;
            }
            listView.rowDragViewY = viewPos.y;
            listView.updateRowDragTarget(viewPos.y);
        }

        onReleased: clearRowDrag()
        onCanceled: clearRowDrag()
    }

    // Click anywhere empty to drop keyboard focus, disarming an armed cycle or
    // per-profile select-key capture field. Topmost among the page content so
    // it sees every press first, but passes them through so the list drag and
    // controls keep working. (The dialogs below are modal popups on their own
    // layer, unaffected by this.)
    FocusSink {}

    ConfirmDialog {
        id: confirmDialog
        titleText: qsTr("Delete mapping")
        confirmText: qsTr("Delete")
    }

    ConfirmDialog {
        id: profileConfirm
        titleText: qsTr("Delete profile")
        confirmText: qsTr("Delete")
    }

    ConfirmDialog {
        id: composedDeleteConfirm
        titleText: qsTr("Delete variant")
        confirmText: qsTr("Delete")
    }

    ConfirmDialog {
        id: usageResetConfirm
        titleText: qsTr("Reset usage data")
        messageText: qsTr("Clear the learned usage frequencies? The sort setting itself stays; only the counts are forgotten. This cannot be undone.")
        confirmText: qsTr("Reset")
    }

    // Display name of a profile File, for the composed-view delete confirm.
    function profileNameForFile(file) {
        if (!root.profilesModel)
            return file;
        const names = root.profilesModel.profileNames();
        for (let i = 0; i < names.length; ++i)
            if (root.profilesModel.fileForRow(i) === file)
                return names[i];
        return file;
    }

    // Scroll off-screen header controls into view only when focus arrives via
    // Tab or Shift+Tab (tracked by TabFocusTracker on the window so this works
    // on Qt 6.4 too). Window refocus, mouse clicks, and touch input leave
    // contentY untouched.
    Connections {
        target: listView.Window.window
        function onActiveFocusItemChanged() {
            if (!tabFocusTracker.lastFocusByTab
                || !root.visible || !listView.headerItem)
                return;
            const focused = listView.Window.activeFocusItem;
            if (focused && listView.itemInHeader(focused))
                listView.ensureItemVisible(focused, Theme.spacingMd);
        }
    }

    function focusAdd() {
        if (!listView.headerItem || !listView.headerItem.addCard
            || !listView.headerItem.addCard.visible)
            return;
        const card = listView.headerItem.addCard;
        listView.ensureItemVisible(card, Theme.spacingMd);
        card.focusInput();
    }
}
