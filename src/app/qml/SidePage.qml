// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T

// A page over the right side of the window, so that one sees at once what a choice on it
// does. What is put into it stands in a column that scrolls.
FocusScope {
    id: root

    property string title
    property string closeName // of the button that closes it
    property Item first: null // gets the focus when it opens
    default property alias parts: column.data
    readonly property alias partsWidth: column.width
    readonly property alias shownPart: flick.shownPart
    property bool open: false
    property bool usable: true // closes when it no longer is
    property color accent: Theme.ink
    property Item opener: null // the button
    property Item view: null // what has the focus when there is no page
    property bool byButton: false
    signal opened

    function toggle() {
        open ? close() : show();
    }
    function show() {
        byButton = opener !== null && opener.activeFocus;
        open = true;
        opened();
        first?.forceActiveFocus(Qt.ShortcutFocusReason);
    }
    function close() {
        if (!open)
            return;
        // Not if the focus is in the mixer already. Also while the page is hidden.
        if (focus)
            (byButton ? opener : view)?.forceActiveFocus(Qt.OtherFocusReason);
        open = false;
    }
    // How much of a view's width is under the page.
    function overlap(view: Item): real {
        // Named here, because mapToItem does not say when its result changes.
        if (!open || width + x + view.x + view.width <= 0)
            return 0;
        return Math.max(0, Math.min(view.width, view.width - mapToItem(view, 0, 0).x));
    }
    // Brings something on the page into view, or as much of a part as there is room for.
    function reveal(item: Item) { flick.reveal(item); }
    function showPart(part: Item) { flick.show(part); }
    function scrollBy(pixels: real) {
        flick.contentY = Math.max(0, Math.min(flick.contentY + pixels, flick.contentHeight - flick.height));
    }
    onUsableChanged: if (!usable) close()

    width: 320
    enabled: open
    visible: opacity > 0
    opacity: open ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.transition } }

    // --- The page

    Rectangle {
        anchors.fill: parent
        color: Theme.page
        Rectangle {
            width: 1
            height: parent.height
            color: Theme.line
        }
    }
    // Nothing gets through to what is below.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: {}
    }

    Label {
        x: 16
        height: 44
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 19
        font.weight: Font.DemiBold
        text: root.title
    }
    PageAction {
        objectName: root.closeName
        accent: root.accent
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: 8
        text: qsTr("Close")
        onActivated: root.close()
    }

    Flickable {
        id: flick

        // Brings what the keyboard is on into view.
        readonly property Item focusItem: root.activeFocus ? root.Window.activeFocusItem : null
        onFocusItemChanged: {
            shownPart = null;
            if (!focusItem || !column.contains(column.mapFromItem(focusItem, focusItem.width / 2, 1))) // some stick out at the left
                return;
            reveal(focusItem);
        }
        function reveal(item: Item) {
            if (!item) // gone since it asked for this
                return;
            const top = item.mapToItem(column, 0, 0).y;
            contentY = Math.max(0, Math.min(Math.max(contentY, top + item.height + 12 - height), top - 28));
        }

        // As much of a part as there is room for, also while it still grows. Until the
        // user goes somewhere else.
        property Item shownPart: null
        function show(part: Item) {
            shownPart = part;
            contentY = Math.max(0, Math.min(Math.max(contentY, part.y + part.height + 20 - height), part.y - 8));
        }
        onMovementStarted: shownPart = null

        anchors.fill: parent
        anchors.topMargin: 44
        contentHeight: column.height + (Theme.bevel ? 28 : 20)
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: ScrollHandle {}

        Column {
            id: column
            x: 16
            y: Theme.bevel ? 8 : 4
            width: flick.width - 32
            spacing: Theme.bevel ? 28 : 24
        }
    }
}
