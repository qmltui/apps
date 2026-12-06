pragma ComponentBehavior: Bound
import QtQml
import QmlTui
import QmlTui.Image

// Album Art & Technical Track Inspector tile backed by QmlTui.Image.
// Renders embedded cover art, sidecar cover.jpg/png, or procedural Demo cassette
// art via HalfBlock / Kitty / Sixel / Braille / ASCII (click image to cycle mode).
Item {
    id: artTile

    required property AudioEngine engine
    property int renderModeIndex: 0 // 0=Auto, 1=HalfBlock, 2=Braille, 3=ASCII

    readonly property int currentRenderMode: {
        if (renderModeIndex === 1)
            return Image.HalfBlock;
        if (renderModeIndex === 2)
            return Image.Braille;
        if (renderModeIndex === 3)
            return Image.ASCII;
        return Image.Auto;
    }

    readonly property string renderModeName: ["Auto", "HalfBlock", "Braille", "ASCII"][renderModeIndex] || "Auto"

    Row {
        id: layoutRow
        anchors.fill: parent
        spacing: 2

        readonly property int artWidth: Math.max(12, Math.min(Math.floor(width * 0.48), height * 2))
        readonly property int infoWidth: Math.max(12, width - artWidth - 2)

        // Left: Cover Art Frame
        Rectangle {
            width: layoutRow.artWidth
            height: parent.height
            color: Theme.lcdBackground
            border {
                style: Border.Single
                color: Theme.frame
            }

            Image {
                visible: artTile.engine.hasCoverArt
                anchors.fill: parent
                image: artTile.engine.coverArtImage
                renderMode: artTile.currentRenderMode
                fillMode: Image.PreserveAspectFit
            }

            Column {
                visible: !artTile.engine.hasCoverArt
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

            MouseArea {
                anchors.fill: parent
                onClicked: artTile.renderModeIndex = (artTile.renderModeIndex + 1) % 4
            }
        }

        // Right: Technical Track Metadata Card
        Column {
            width: layoutRow.infoWidth
            height: parent.height
            clip: true
            spacing: 0

            Text {
                text: Theme.fitText(artTile.engine.title || "No Track Loaded", parent.width)
                color: Theme.titleBarGold
                bold: true
            }
            Text {
                text: Theme.fitText(artTile.engine.artist || "Unknown Artist", parent.width)
                color: Theme.ledGreen
                bold: true
            }
            Text {
                visible: artTile.engine.album.length > 0
                text: Theme.fitText(artTile.engine.album, parent.width)
                color: Theme.subtle
            }
            Text {
                text: ""
                color: Theme.text
            }
            Text {
                text: Theme.fitText("FORMAT  " + (artTile.engine.codec || "PCM") + (artTile.engine.bitDepth > 0 ? (" " + artTile.engine.bitDepth + "-bit") : ""), parent.width)
                color: Theme.text
            }
            Text {
                text: Theme.fitText("RATE    " + artTile.engine.sampleRateKhz + " kHz · " + (artTile.engine.stereo ? "Stereo" : "Mono"), parent.width)
                color: Theme.text
            }
            Text {
                text: Theme.fitText("BITRATE " + (artTile.engine.bitrateKbps > 0 ? (artTile.engine.bitrateKbps + " kbps") : "—"), parent.width)
                color: Theme.text
            }
            Text {
                text: Theme.fitText("EQ      " + (artTile.engine.eqEnabled ? artTile.engine.eqPresetName : "BYPASS"), parent.width)
                color: artTile.engine.eqEnabled ? Theme.accent : Theme.muted
            }
            Text {
                text: ""
                color: Theme.text
            }
            Text {
                text: Theme.fitText("ART     " + (artTile.engine.coverArtSourceLabel || "None") + " [" + artTile.renderModeName + "]", parent.width)
                color: Theme.text
                dim: true
            }
        }
    }
}
