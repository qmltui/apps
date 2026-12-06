pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Offline synchronized lyrics viewer (reads local .lrc sidecar or embedded tag
// via engine.lyrics). Highlights the active line and supports click-to-seek.
Item {
    id: lyricsView

    required property AudioEngine engine
    readonly property LyricsModel model: engine.lyrics

    Connections {
        target: lyricsView.model
        function onActiveIndexChanged() {
            const idx = lyricsView.model.activeIndex;
            if (idx >= 0 && idx < lyricList.count)
                lyricList.currentIndex = idx;
        }
    }

    Column {
        anchors.fill: parent
        spacing: 1

        Item {
            visible: lyricsView.model.hasLyrics
            width: parent.width
            height: 1

            Text {
                anchors.left: parent.left
                text: Theme.fitText(lyricsView.engine.artist ? (lyricsView.engine.artist + " — " + lyricsView.engine.title) : lyricsView.engine.title, Math.max(8, parent.width - 18))
                color: Theme.subtle
                bold: true
            }
            Text {
                anchors.right: parent.right
                text: lyricsView.model.sourceLabel
                color: Theme.text
                dim: true
            }
        }

        ListView {
            id: lyricList
            visible: lyricsView.model.hasLyrics
            width: parent.width
            height: Math.max(1, parent.height - 2)
            clip: true
            focusPolicy: Qt.NoFocus
            model: lyricsView.model

            delegate: Rectangle {
                id: lineDel

                required property int index
                required property string text
                required property string timeText
                required property int timeMs

                readonly property bool isActive: lineDel.index === lyricsView.model.activeIndex
                readonly property bool isPast: lyricsView.model.synced && lyricsView.model.activeIndex >= 0 && lineDel.index < lyricsView.model.activeIndex

                width: lyricList.width
                height: 1
                color: isActive ? Theme.playlistSelectedBg : "default"

                Row {
                    anchors.fill: parent
                    spacing: 1

                    Text {
                        visible: lineDel.timeText.length > 0
                        text: lineDel.timeText
                        color: lineDel.isActive ? Theme.titleBarGold : Theme.muted
                        dim: !lineDel.isActive
                    }
                    Text {
                        text: lineDel.isActive ? "▸" : " "
                        color: Theme.ledGreen
                        bold: true
                    }
                    Text {
                        width: Math.max(4, lineDel.width - (lineDel.timeText.length > 0 ? 8 : 3))
                        text: Theme.fitText(lineDel.text, width)
                        color: lineDel.isActive ? Theme.ledGreen : Theme.text
                        bold: lineDel.isActive
                        dim: !lineDel.isActive && lineDel.isPast
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        if (lineDel.timeMs >= 0)
                            lyricsView.engine.seekToMs(lineDel.timeMs);
                    }
                }
            }
        }

        Column {
            visible: !lyricsView.model.hasLyrics
            anchors.centerIn: parent
            spacing: 1

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "No local lyrics found for this track"
                color: Theme.subtle
                bold: true
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Place a matching <track>.lrc file beside the audio file"
                color: Theme.text
                dim: true
            }
        }
    }
}
