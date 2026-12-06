pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Compact 2-column keyboard and mouse shortcut overlay opened with ? or H.
Popup {
    id: helpDialog

    signal closedAndRestoreFocus

    modal: true
    dimBackground: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnOutsideClick
    anchors.centerIn: parent
    width: Math.min(82, Math.max(54, parent ? parent.width - 4 : 78))
    height: Math.min(22, Math.max(16, parent ? parent.height - 4 : 20))

    onOpened: {
        helpDialog.forceActiveFocus();
    }

    onClosed: {
        helpDialog.closedAndRestoreFocus();
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space || (event.text && (event.text.toLowerCase() === "h" || event.text === "?" || event.text.toLowerCase() === "q"))) {
            helpDialog.close();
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
                text: "⚡ QTAPE // KEYBOARD & MOUSE SHORTCUTS"
                color: Theme.header
                bold: true
            }
            Text {
                anchors.right: parent.right
                text: "[Esc Close]"
                color: Theme.text
                dim: true
                MouseArea {
                    anchors.fill: parent
                    onClicked: helpDialog.close()
                }
            }
        }

        Row {
            id: cols
            width: parent.width
            spacing: 2

            readonly property int colW: Math.max(22, Math.floor((width - 2) / 2))

            Column {
                width: cols.colW
                clip: true
                spacing: 0

                Text {
                    text: "TRANSPORT & PLAYBACK"
                    color: Theme.accent
                    bold: true
                }
                Text {
                    text: "Spc / C      Play / Pause"
                    color: Theme.text
                }
                Text {
                    text: "Z X C V B    Prev Play Pause Stop Next"
                    color: Theme.text
                }
                Text {
                    text: "← / →        Seek ±5s (Shift ±30s)"
                    color: Theme.text
                }
                Text {
                    text: "+ / - / M    Volume ±5% / Mute"
                    color: Theme.text
                }
                Text {
                    text: ", / .        Balance L / R"
                    color: Theme.text
                }
                Text {
                    text: "; / ' / \\    Speed -0.1 / +0.1 / 1x"
                    color: Theme.text
                }
                Text {
                    text: "I / O / U    Set A / B Loop / Clear"
                    color: Theme.text
                }
                Text {
                    text: "S / R / T    Shuffle / Repeat / Clock"
                    color: Theme.text
                }
                Text {
                    text: ""
                    color: Theme.text
                }
                Text {
                    text: "PLAYLIST & BROWSER"
                    color: Theme.accent
                    bold: true
                }
                Text {
                    text: "L            Browse Files / Monitor"
                    color: Theme.text
                }
                Text {
                    text: "J or /       Jump to File (search)"
                    color: Theme.text
                }
                Text {
                    text: "↑ / ↓ / Ret  Move cursor & play"
                    color: Theme.text
                }
                Text {
                    text: "E / Alt+↑↓   Queue Next / Reorder"
                    color: Theme.text
                }
                Text {
                    text: "Del / Ctrl+S Remove / Save .m3u8"
                    color: Theme.text
                }
            }

            Column {
                width: cols.colW
                clip: true
                spacing: 0

                Text {
                    text: "STUDIO METERING & SCOPE"
                    color: Theme.accent
                    bold: true
                }
                Text {
                    text: "W            Cycle Wing Visualizer"
                    color: Theme.text
                }
                Text {
                    text: "F            Freeze / Hold Scope"
                    color: Theme.text
                }
                Text {
                    text: "G            Toggle L/R vs Mid/Side"
                    color: Theme.text
                }
                Text {
                    text: "[ / ]        Scope Low-Pass Filter"
                    color: Theme.text
                }
                Text {
                    text: "{ / }        Scope Timebase Window"
                    color: Theme.text
                }
                Text {
                    text: "A            Braille Dot Color Blend"
                    color: Theme.text
                }
                Text {
                    text: ""
                    color: Theme.text
                }
                Text {
                    text: "WORKSPACE, EQ & SKINS"
                    color: Theme.accent
                    bold: true
                }
                Text {
                    text: "0            3-Row Shade Mode (tmux)"
                    color: Theme.text
                }
                Text {
                    text: "1 / 2 / 5    Deck / Playlist / 10-Band EQ"
                    color: Theme.text
                }
                Text {
                    text: "3 / 4        Spectrum / Scope·Lyrics·Art"
                    color: Theme.text
                }
                Text {
                    text: "Y            Cycle 10-Band EQ Preset"
                    color: Theme.text
                }
                Text {
                    text: "K            Cycle 16-color ANSI Skin"
                    color: Theme.text
                }
                Text {
                    text: "? / H / Q    This Help / Quit"
                    color: Theme.text
                }
            }
        }
    }
}
