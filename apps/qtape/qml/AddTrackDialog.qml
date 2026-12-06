pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Interactive Load / Browse Media modal opened with L:
//   - Top path / URL input (supports ~ expansion, local paths, .m3u/.pls, and stream URLs)
//   - Live directory browser backed by FileBrowserModel (Up/Down, Enter to open/load,
//     Space to append without closing, Backspace to go up)
//   - Quick actions: Load Current Dir, ~/Music jump, Demo Album, Append/Replace mode
Popup {
    id: dialog

    required property AudioEngine engine
    property bool appendMode: true
    // 0: pathInput, 1: browserList, 2: loadDir, 3: demoAlbum, 4: cancel, 5: modeToggle
    property int focusedAction: 0
    property string initialDir: ""

    signal closedAndRestoreFocus
    signal browseDirChanged(string dirPath)

    FileBrowserModel {
        id: browserModel
        onCurrentPathChanged: dialog.browseDirChanged(browserModel.currentPath)
    }

    function setFocusedAction(action: int) {
        dialog.focusedAction = action;
        if (action === 0)
            pathInput.forceActiveFocus();
        else
            dialog.forceActiveFocus();
    }

    function loadInputs(inputs: list<string>, closeAfter: bool) {
        if (!inputs || inputs.length === 0)
            return;
        if (dialog.appendMode)
            dialog.engine.appendPlaylistInputs(inputs);
        else
            dialog.engine.loadPlaylist(inputs);
        if (closeAfter)
            dialog.close();
    }

    function loadDemo() {
        dialog.engine.loadDemoAlbum();
        dialog.close();
    }

    function submitPath() {
        const trimmed = pathInput.text.trim();
        if (trimmed.length === 0) {
            // Empty input loads the currently browsed directory
            dialog.loadInputs([browserModel.currentPath], true);
            return;
        }
        dialog.loadInputs([trimmed], true);
    }

    function activateBrowserRow(index: int, appendWithoutClosing: bool) {
        if (index < 0 || index >= browserModel.count)
            return;
        if (appendWithoutClosing) {
            if (browserModel.isParentAt(index))
                return;
            const path = browserModel.pathAt(index);
            if (path.length > 0)
                dialog.engine.appendPlaylistInputs([path]);
            return;
        }
        const selectedFile = browserModel.activateIndex(index);
        if (selectedFile.length > 0) {
            dialog.loadInputs([selectedFile], true);
        } else {
            browserList.currentIndex = 0;
        }
    }

    function activateFocusedAction() {
        if (dialog.focusedAction === 0) {
            dialog.submitPath();
        } else if (dialog.focusedAction === 1) {
            dialog.activateBrowserRow(browserList.currentIndex, false);
        } else if (dialog.focusedAction === 2) {
            dialog.loadInputs([browserModel.currentPath], true);
        } else if (dialog.focusedAction === 3) {
            dialog.loadDemo();
        } else if (dialog.focusedAction === 4) {
            dialog.close();
        } else if (dialog.focusedAction === 5) {
            dialog.appendMode = !dialog.appendMode;
        }
    }

    modal: true
    dimBackground: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: parent
    width: Math.min(74, Math.max(46, parent ? parent.width - 6 : 66))
    height: Math.min(20, Math.max(12, parent ? parent.height - 4 : 18))

    onOpened: {
        if (dialog.initialDir.length > 0)
            browserModel.currentPath = dialog.initialDir;
        browserModel.refresh();
        browserList.currentIndex = 0;
        dialog.setFocusedAction(0);
    }

    onClosed: {
        dialog.closedAndRestoreFocus();
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            dialog.close();
            event.accepted = true;
        } else if ((event.modifiers & (Qt.ControlModifier | Qt.AltModifier)) && event.key === Qt.Key_D) {
            dialog.loadDemo();
            event.accepted = true;
        } else if ((event.modifiers & (Qt.ControlModifier | Qt.AltModifier)) && event.key === Qt.Key_M) {
            dialog.appendMode = !dialog.appendMode;
            event.accepted = true;
        } else if (event.key === Qt.Key_Tab) {
            dialog.setFocusedAction((dialog.focusedAction + 1) % 6);
            event.accepted = true;
        } else if (event.key === Qt.Key_Backtab) {
            dialog.setFocusedAction((dialog.focusedAction + 5) % 6);
            event.accepted = true;
        } else if (dialog.focusedAction === 0 && event.key === Qt.Key_Down) {
            dialog.setFocusedAction(1);
            event.accepted = true;
        } else if (dialog.focusedAction === 1) {
            if (event.key === Qt.Key_Down) {
                if (browserList.currentIndex + 1 < browserModel.count)
                    browserList.currentIndex += 1;
                else
                    dialog.setFocusedAction(2);
                event.accepted = true;
            } else if (event.key === Qt.Key_Up) {
                if (browserList.currentIndex > 0)
                    browserList.currentIndex -= 1;
                else
                    dialog.setFocusedAction(0);
                event.accepted = true;
            } else if (event.key === Qt.Key_Backspace || event.key === Qt.Key_Left) {
                browserModel.goUp();
                browserList.currentIndex = 0;
                event.accepted = true;
            } else if (event.key === Qt.Key_Right || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                dialog.activateBrowserRow(browserList.currentIndex, false);
                event.accepted = true;
            } else if (event.key === Qt.Key_Space) {
                dialog.activateBrowserRow(browserList.currentIndex, true);
                event.accepted = true;
            }
        } else if (dialog.focusedAction >= 2 && dialog.focusedAction <= 4) {
            if (event.key === Qt.Key_Up) {
                dialog.setFocusedAction(1);
                event.accepted = true;
            } else if (event.key === Qt.Key_Right) {
                dialog.setFocusedAction(dialog.focusedAction === 4 ? 2 : dialog.focusedAction + 1);
                event.accepted = true;
            } else if (event.key === Qt.Key_Left) {
                dialog.setFocusedAction(dialog.focusedAction === 2 ? 4 : dialog.focusedAction - 1);
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                dialog.activateFocusedAction();
                event.accepted = true;
            }
        } else if (dialog.focusedAction === 5) {
            if (event.key === Qt.Key_Down) {
                dialog.setFocusedAction(0);
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                dialog.activateFocusedAction();
                event.accepted = true;
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.panel
        border {
            style: Border.Rounded
            color: Theme.activeFrame
        }
    }

    Column {
        id: innerCol
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        anchors.leftMargin: 2
        anchors.rightMargin: 2
        spacing: 1

        // Row 0: Title + Mode Toggle
        Item {
            width: parent.width
            height: 1

            Text {
                anchors.left: parent.left
                text: "LOAD / BROWSE MEDIA"
                color: Theme.header
                bold: true
            }
            Row {
                anchors.right: parent.right
                spacing: 2

                Text {
                    text: "~/Music"
                    color: Theme.subtle
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            browserModel.jumpToMusicDir();
                            browserList.currentIndex = 0;
                        }
                    }
                }
                Text {
                    text: {
                        const label = dialog.appendMode ? "mode: append" : "mode: replace";
                        return dialog.focusedAction === 5 ? ("[" + label + "]") : label;
                    }
                    color: Theme.accent
                    bold: dialog.focusedAction === 5
                    underline: dialog.focusedAction === 5
                    MouseArea {
                        anchors.fill: parent
                        onClicked: dialog.appendMode = !dialog.appendMode
                    }
                }
            }
        }

        // Row 1: Path or URL Input
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.playlistSelectedBg
            border.style: Border.None

            Row {
                anchors.fill: parent
                spacing: 1

                Text {
                    text: ">"
                    color: dialog.focusedAction === 0 ? Theme.accent : Theme.muted
                    bold: true
                }
                TextInput {
                    id: pathInput
                    width: Math.max(4, parent.width - 2)
                    height: 1
                    color: Theme.text
                    placeholderText: "Path, ~/Music, .m3u8, or stream URL (Down to browse)"
                    placeholderColor: Theme.muted
                    cursorVisible: dialog.focusedAction === 0
                    cursorColor: Theme.accent
                    onAccepted: dialog.submitPath()
                }
            }
        }

        // Row 2: Current Directory Bar
        Item {
            id: dirBar
            width: parent.width
            height: 1

            readonly property string dirText: Theme.fitText("DIR " + browserModel.currentPath, Math.max(8, width - 14))

            Text {
                anchors.left: parent.left
                text: dirBar.dirText
                color: dialog.focusedAction === 1 ? Theme.accent : Theme.subtle
                bold: dialog.focusedAction === 1
            }
            Text {
                anchors.right: parent.right
                text: String(browserModel.count) + " items"
                color: Theme.text
                dim: true
            }
        }

        // Browser File List
        Item {
            width: parent.width
            height: Math.max(3, innerCol.height - 8)

            ListView {
                id: browserList
                anchors.fill: parent
                clip: true
                focusPolicy: Qt.NoFocus
                model: browserModel

                onItemActivated: index => {
                    dialog.setFocusedAction(1);
                    dialog.activateBrowserRow(index, false);
                }

                delegate: Rectangle {
                    id: fileRow

                    required property int index
                    required property string name
                    required property bool isDir
                    required property bool isPlaylist
                    required property string sizeText

                    readonly property bool isSel: fileRow.index === browserList.currentIndex
                    readonly property string prefix: isSel && dialog.focusedAction === 1 ? "▸ " : "  "

                    width: browserList.width
                    height: 1
                    color: (isSel && dialog.focusedAction === 1) ? Theme.playlistSelectedBg : "default"

                    Text {
                        x: 0
                        width: Math.max(0, fileRow.width - fileRow.sizeText.length - 2)
                        text: Theme.fitText(fileRow.prefix + fileRow.name, Math.max(0, fileRow.width - fileRow.sizeText.length - 2))
                        color: fileRow.isDir ? Theme.header : fileRow.isPlaylist ? Theme.scopeRight : Theme.text
                        bold: fileRow.isDir || (fileRow.isSel && dialog.focusedAction === 1)
                    }

                    Text {
                        anchors.right: parent.right
                        text: fileRow.sizeText
                        color: Theme.text
                        dim: true
                    }
                }
            }
        }

        // Bottom Actions
        Item {
            width: parent.width
            height: 1

            Row {
                anchors.left: parent.left
                spacing: 2

                Text {
                    text: dialog.focusedAction === 2 ? "[load dir]" : "load dir"
                    color: Theme.accent
                    bold: true
                    underline: dialog.focusedAction === 2
                    MouseArea {
                        anchors.fill: parent
                        onClicked: dialog.loadInputs([browserModel.currentPath], true)
                    }
                }
                Text {
                    text: dialog.focusedAction === 3 ? "[demo album]" : "demo album"
                    color: Theme.header
                    bold: dialog.focusedAction === 3
                    underline: dialog.focusedAction === 3
                    MouseArea {
                        anchors.fill: parent
                        onClicked: dialog.loadDemo()
                    }
                }
                Text {
                    visible: dialog.engine.multimediaAvailable
                    text: "monitor"
                    color: Theme.scopeRight
                    bold: dialog.engine.source === AudioEngine.Monitor
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            dialog.engine.useMonitor(-1);
                            dialog.close();
                        }
                    }
                }
                Text {
                    text: dialog.focusedAction === 4 ? "[cancel]" : "cancel"
                    color: Theme.text
                    dim: dialog.focusedAction !== 4
                    bold: dialog.focusedAction === 4
                    underline: dialog.focusedAction === 4
                    MouseArea {
                        anchors.fill: parent
                        onClicked: dialog.close()
                    }
                }
            }

            Text {
                visible: parent.width >= 58
                anchors.right: parent.right
                text: "Spc:+add · Bksp:up"
                color: Theme.text
                dim: true
            }
        }
    }
}
