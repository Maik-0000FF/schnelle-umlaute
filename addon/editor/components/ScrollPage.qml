import QtQuick
import QtQuick.Controls
import SchnelleUmlaute

ScrollView {
    id: root
    clip: true

    // Tolerance in pixels before showing the vertical scrollbar, absorbing
    // sub-pixel rounding from fractional font metrics or layout heights.
    readonly property int overflowTolerance: 1

    // Show the vertical scrollbar whenever the page overflows so it is
    // immediately discoverable and draggable on small screens (Qt Basic
    // style's AsNeeded hides the bar completely when idle).
    ScrollBar.vertical.policy:
        (contentItem && contentItem.contentHeight > height + overflowTolerance)
            ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
    ScrollBar.horizontal.policy:
        contentWidth > width ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff

    contentWidth: Math.max(width, Theme.pageMinWidth)
}
