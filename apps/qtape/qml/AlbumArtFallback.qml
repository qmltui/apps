pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Fallback Album Art & Technical Track Inspector tile compiled when QmlTui.Image
// is disabled (-DQMLTUI_ENABLE_IMAGE=OFF). Zero QmlTui.Image import dependency.
Item {
    id: artFallback

    required property AudioEngine engine

    Row {
        id: layoutRow
        anchors.fill: parent
        spacing: 2

        readonly property int artWidth: Math.max(14, Math.min(20, Math.floor(width * 0.4)))
        readonly property int infoWidth: Math.max(12, width - artWidth - 2)

        Rectangle {
            width: layoutRow.artWidth
            height: parent.height
            color: Theme.lcdBackground
            border {
                style: Border.Single
                color: Theme.frame
            }

            Column {
                anchors.centerIn: parent
                spacing: 0
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "┌──────────┐"
                    color: Theme.border
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "│ ◉  ══  ◉ │"
                    color: Theme.header
                    bold: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "│  QTAPE   │"
                    color: Theme.ledGreen
                    bold: true
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "└──────────┘"
                    color: Theme.border
                }
            }
        }

        Column {
            width: layoutRow.infoWidth
            height: parent.height
            clip: true
            spacing: 0

            Text {
                text: Theme.fitText(artFallback.engine.title || "No Track Loaded", parent.width)
                color: Theme.titleBarGold
                bold: true
            }
            Text {
                text: Theme.fitText(artFallback.engine.artist || "Unknown Artist", parent.width)
                color: Theme.ledGreen
                bold: true
            }
            Text {
                visible: artFallback.engine.album.length > 0
                text: Theme.fitText(artFallback.engine.album, parent.width)
                color: Theme.subtle
            }
            Text {
                text: ""
                color: Theme.text
            }
            Text {
                text: Theme.fitText("FORMAT  " + (artFallback.engine.codec || "PCM"), parent.width)
                color: Theme.text
            }
            Text {
                text: Theme.fitText("RATE    " + artFallback.engine.sampleRateKhz + " kHz · " + (artFallback.engine.stereo ? "Stereo" : "Mono"), parent.width)
                color: Theme.text
            }
            Text {
                text: Theme.fitText("EQ      " + (artFallback.engine.eqEnabled ? artFallback.engine.eqPresetName : "BYPASS"), parent.width)
                color: artFallback.engine.eqEnabled ? Theme.accent : Theme.muted
            }
        }
    }
}
