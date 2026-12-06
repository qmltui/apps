pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Classic Winamp "J" Jump-to-File modal: fuzzy/token search across the active
// playlist with immediate Enter-to-play and E-to-enqueue ("Play Next").
Popup {
    id: jumpDialog

    required property AudioEngine engine
    property var matches: []

    signal closedAndRestoreFocus
    signal trackActionFlashed(string message)

    function refreshMatches() {
        jumpDialog.matches = jumpDialog.engine.searchPlaylist(queryInput.text);
        if (resultList.count > 0)
            resultList.currentIndex = 0;
    }

    function playCurrentMatch() {
        if (resultList.currentIndex < 0 || resultList.currentIndex >= jumpDialog.matches.length)
            return;
        const item = jumpDialog.matches[resultList.currentIndex];
        jumpDialog.engine.playTrackAt(item.index);
        jumpDialog.close();
    }

    function enqueueCurrentMatch() {
        if (resultList.currentIndex < 0 || resultList.currentIndex >= jumpDialog.matches.length)
            return;
        const item = jumpDialog.matches[resultList.currentIndex];
        jumpDialog.engine.enqueueTrackAt(item.index);
        jumpDialog.refreshMatches();
        jumpDialog.trackActionFlashed("QUEUE: " + item.displayTitle);
    }

    modal: true
    dimBackground: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: parent
    width: Math.min(68, Math.max(44, parent ? parent.width - 8 : 60))
    height: Math.min(18, Math.max(10, parent ? parent.height - 6 : 16))

    onOpened: {
        queryInput.text = "";
        jumpDialog.refreshMatches();
        queryInput.forceActiveFocus();
    }

    onClosed: {
        jumpDialog.closedAndRestoreFocus();
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            jumpDialog.close();
            event.accepted = true;
        } else if (event.key === Qt.Key_Down) {
            if (resultList.count > 0)
                resultList.currentIndex = Math.min(resultList.count - 1, resultList.currentIndex + 1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Up) {
            if (resultList.count > 0)
                resultList.currentIndex = Math.max(0, resultList.currentIndex - 1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            jumpDialog.playCurrentMatch();
            event.accepted = true;
        } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_E) {
            jumpDialog.enqueueCurrentMatch();
            event.accepted = true;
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
        id: col
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        anchors.leftMargin: 2
        anchors.rightMargin: 2
        spacing: 1

        Item {
            width: parent.width
            height: 1

            Text {
                anchors.left: parent.left
                text: "JUMP TO FILE"
                color: Theme.header
                bold: true
            }
            Text {
                anchors.right: parent.right
                text: String(jumpDialog.matches.length) + " / " + String(jumpDialog.engine.playlistCount)
                color: Theme.text
                dim: true
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.playlistSelectedBg
            border.style: Border.None

            Row {
                anchors.fill: parent
                spacing: 1

                Text {
                    text: "/"
                    color: Theme.accent
                    bold: true
                }
                TextInput {
                    id: queryInput
                    width: Math.max(4, parent.width - 2)
                    height: 1
                    color: Theme.text
                    placeholderText: "Type artist, title, or album..."
                    placeholderColor: Theme.muted
                    cursorVisible: true
                    cursorColor: Theme.accent
                    onTextChanged: jumpDialog.refreshMatches()
                    onAccepted: jumpDialog.playCurrentMatch()
                }
            }
        }

        Item {
            width: parent.width
            height: Math.max(3, col.height - 6)

            ListView {
                id: resultList
                anchors.fill: parent
                clip: true
                focusPolicy: Qt.NoFocus
                model: jumpDialog.matches

                onItemActivated: index => {
                    resultList.currentIndex = index;
                    jumpDialog.playCurrentMatch();
                }

                delegate: Rectangle {
                    id: resRow

                    required property int index
                    required property var modelData

                    readonly property bool isSel: resRow.index === resultList.currentIndex
                    readonly property bool isCur: Boolean(resRow.modelData && resRow.modelData.current)
                    readonly property int qPos: (resRow.modelData && resRow.modelData.queuePos) ? resRow.modelData.queuePos : 0
                    readonly property string durStr: (resRow.modelData && resRow.modelData.durationText) ? resRow.modelData.durationText : "--:--"
                    readonly property string qBadge: qPos > 0 ? ("[Q" + qPos + "] ") : ""
                    readonly property string label: {
                        const prefix = isCur ? "▶ " : (isSel ? "▸ " : "  ");
                        const num = resRow.modelData ? resRow.modelData.number : (resRow.index + 1);
                        const title = resRow.modelData ? resRow.modelData.displayTitle : "";
                        return prefix + num + ". " + qBadge + title;
                    }

                    width: resultList.width
                    height: 1
                    color: isSel ? Theme.playlistSelectedBg : "default"

                    Text {
                        x: 0
                        width: Math.max(0, resRow.width - resRow.durStr.length - 2)
                        text: Theme.fitText(resRow.label, Math.max(0, resRow.width - resRow.durStr.length - 2))
                        color: resRow.isCur ? Theme.playlistActive : Theme.playlistText
                        bold: resRow.isCur || resRow.isSel
                    }

                    Text {
                        anchors.right: parent.right
                        text: resRow.durStr
                        color: resRow.isCur ? Theme.playlistActive : Theme.text
                        dim: !resRow.isCur
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: jumpDialog.matches.length === 0
                text: "No matching tracks"
                color: Theme.text
                dim: true
            }
        }

        Row {
            spacing: 3

            Text {
                text: "Enter Play"
                color: Theme.accent
                bold: true
                MouseArea {
                    anchors.fill: parent
                    onClicked: jumpDialog.playCurrentMatch()
                }
            }
            Text {
                text: "Ctrl+E Queue"
                color: Theme.header
                MouseArea {
                    anchors.fill: parent
                    onClicked: jumpDialog.enqueueCurrentMatch()
                }
            }
            Text {
                text: "Esc Close"
                color: Theme.text
                dim: true
                MouseArea {
                    anchors.fill: parent
                    onClicked: jumpDialog.close()
                }
            }
        }
    }
}
