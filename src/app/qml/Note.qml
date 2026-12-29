// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

// A sentence or two below what they are about.
Label {
    width: parent?.width ?? 0
    wrapMode: Text.Wrap
    color: Theme.dim
    visible: text !== ""
}
