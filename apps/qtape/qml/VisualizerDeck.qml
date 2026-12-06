pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Dedicated Braille Visualizer, Studio Scope, Lyrics & Album Art wing.
// W cycles the right-wing mode:
//   0 = Stereo Scope (L/R or M/S time-domain waveforms)
//   1 = Phosphor Scope (CRT persistence trails)
//   2 = Radial Scope (Circular bass-reactive oscilloscope)
//   3 = XY Goniometer (Studio stereo phase vectorscope)
//   4 = Spectrogram (Scrolling time-vs-frequency waterfall)
//   5 = Synced Lyrics (Local .lrc / embedded lyrics with click-to-seek)
//   6 = Album Art & Technical Track Inspector (QmlTui.Image when available)
Item {
    id: visDeck

    required property AudioEngine engine
    property int visMode: 0
    property bool blendOverlaps: false

    readonly property bool isScopeMode: visMode <= 2
    readonly property bool isCanvasMode: visMode <= 4
    readonly property string modeTitle: {
        switch (visMode) {
        case 1:
            return "PHOSPHOR SCOPE";
        case 2:
            return "RADIAL SCOPE";
        case 3:
            return "XY GONIOMETER";
        case 4:
            return "SPECTROGRAM";
        case 5:
            return "SYNCED LYRICS";
        case 6:
            return "ALBUM ART & INFO";
        default:
            return engine.scopeMidSide ? "MID/SIDE SCOPE" : "STEREO SCOPE";
        }
    }

    signal cycleModeRequested

    Column {
        id: visInner
        anchors.fill: parent
        anchors.leftMargin: 1
        anchors.rightMargin: 1
        spacing: 1

        // Header Row: Mode Title (click cycles) + Clickable Studio Scope HUD
        Item {
            id: visHeaderRow
            width: parent.width
            height: 1

            Text {
                id: visHeader
                anchors.left: parent.left
                text: Theme.fitText((visDeck.isCanvasMode ? "VISUALIZER // " : "INSPECTOR // ") + visDeck.modeTitle, Math.max(12, visHeaderRow.width - hudRow.implicitWidth - 2))
                color: Theme.header
                bold: true
                MouseArea {
                    anchors.fill: parent
                    onClicked: visDeck.cycleModeRequested()
                }
            }

            Row {
                id: hudRow
                visible: visHeaderRow.width >= 42
                anchors.right: parent.right
                spacing: 1

                Text {
                    visible: visDeck.isScopeMode && visDeck.engine.scopeLowPassHz > 0
                    text: "LPF:" + visDeck.engine.scopeLowPassLabel
                    color: Theme.warning
                    MouseArea {
                        anchors.fill: parent
                        onClicked: visDeck.engine.stepScopeLowPass(-1)
                    }
                }
                Text {
                    visible: visDeck.isScopeMode
                    text: visDeck.engine.scopeTimebaseLabel
                    color: Theme.text
                    dim: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: visDeck.engine.stepScopeTimebase(1)
                    }
                }
                Text {
                    visible: visDeck.visMode <= 1
                    text: visDeck.engine.scopeMidSide ? "M/S" : "L/R"
                    color: visDeck.engine.scopeMidSide ? Theme.titleBarGold : Theme.text
                    dim: !visDeck.engine.scopeMidSide
                    bold: visDeck.engine.scopeMidSide
                    MouseArea {
                        anchors.fill: parent
                        onClicked: visDeck.engine.toggleScopeMidSide()
                    }
                }
                Text {
                    visible: visDeck.isScopeMode && !visDeck.engine.scopeFrozen
                    text: visDeck.engine.scopeTriggered ? "TRIG" : "FREE"
                    color: visDeck.engine.scopeTriggered ? Theme.ledGreen : Theme.muted
                }
                Text {
                    visible: visDeck.isCanvasMode && visDeck.engine.scopeFrozen
                    text: " HOLD "
                    reversed: true
                    bold: true
                    color: Theme.warning
                    MouseArea {
                        anchors.fill: parent
                        onClicked: visDeck.engine.toggleScopeFreeze()
                    }
                }
            }
        }

        // Body Area: Braille Canvas (modes 0..4), Lyrics (5), or Album Art (6)
        Item {
            width: parent.width
            height: Math.max(2, visInner.height - 2)

            Canvas {
                id: visCanvas
                visible: visDeck.isCanvasMode
                anchors.fill: parent
                renderMode: Canvas.RenderMode.Braille
                cellColorMode: visDeck.blendOverlaps ? Canvas.CellColorMode.Average : Canvas.CellColorMode.LastDot
                color: Theme.scopeAccent

                // Mode 0: Stereo / Mid-Side Oscilloscope Traces
                WaveformTrace {
                    visible: visDeck.visMode === 0
                    samples: visDeck.engine.waveformRight
                    color: Theme.scopeRight
                }
                WaveformTrace {
                    visible: visDeck.visMode === 0
                    samples: visDeck.engine.waveformLeft
                    color: Theme.scopeAccent
                }

                // Mode 1: Phosphor CRT Persistence
                PersistenceTrace {
                    visible: visDeck.visMode === 1
                    samples: visDeck.engine.waveformRight
                    color: Theme.scopeRight
                    fadeColor: "ansi:brightblack"
                }
                PersistenceTrace {
                    visible: visDeck.visMode === 1
                    samples: visDeck.engine.waveformLeft
                    color: Theme.scopeAccent
                    fadeColor: "ansi:brightblack"
                }

                // Mode 2: Circular / Radial Oscilloscope
                RadialScopeTrace {
                    visible: visDeck.visMode === 2
                    samples: visDeck.engine.waveformMono
                    bassEnergy: visDeck.engine.bassEnergy
                    color: Theme.scopeAccent
                    fadeColor: "ansi:brightblack"
                }

                // Mode 3: Studio XY Goniometer / Vectorscope
                VectorscopeTrace {
                    visible: visDeck.visMode === 3
                    leftSamples: visDeck.engine.waveformLeft
                    rightSamples: visDeck.engine.waveformRight
                    color: Theme.scopeAccent
                    innerColor: Theme.goniometerInner
                    midColor: Theme.goniometerMid
                    outerColor: Theme.goniometerOuter
                    fadeColor: "ansi:brightblack"
                    gridColor: "ansi:brightblack"
                    showCircle: true
                }

                // Mode 4: Scrolling Spectrogram Waterfall
                SpectrogramTrace {
                    visible: visDeck.visMode === 4
                    bandLevels: visDeck.engine.bandLevels
                    lowColor: "ansi:brightblack"
                    midColor: Theme.accent
                    highColor: Theme.mid
                    hotColor: Theme.secondary
                }
            }

            // Subtle compass labels outside the XY Goniometer outer reference ring
            Item {
                id: goniometerLabels
                visible: visDeck.visMode === 3 && visCanvas.width >= 20 && visCanvas.height >= 10
                anchors.fill: visCanvas

                readonly property real pw: visCanvas.width * 2
                readonly property real ph: visCanvas.height * 4
                readonly property real cx: (pw - 1) * 0.5
                readonly property real cy: (ph - 1) * 0.5
                readonly property real rad: 0.42 * Math.min(pw, ph)
                readonly property int cxCell: Math.round(cx / 2)
                readonly property int cyCell: Math.round(cy / 4)
                readonly property int topY: Math.max(0, Math.round((cy - rad) / 4) - 1)
                readonly property int leftEdge: Math.floor((cx - rad) / 2)
                readonly property int rightEdge: Math.ceil((cx + rad) / 2)
                readonly property int diagDx: Math.round((rad * 0.7071) / 2) + 3
                readonly property int diagDy: Math.round((rad * 0.7071) / 4) + 1
                readonly property bool wideSideMargins: leftEdge >= 3 && (rightEdge + 3 < width)

                Text {
                    x: Math.max(0, Math.min(goniometerLabels.width - 1, goniometerLabels.cxCell))
                    y: goniometerLabels.topY
                    text: "M"
                    color: Theme.text
                    dim: true
                }
                Text {
                    x: Math.max(0, goniometerLabels.cxCell - goniometerLabels.diagDx)
                    y: Math.max(0, goniometerLabels.cyCell - goniometerLabels.diagDy)
                    text: "L"
                    color: Theme.text
                    dim: true
                }
                Text {
                    x: Math.min(goniometerLabels.width - 1, goniometerLabels.cxCell + goniometerLabels.diagDx)
                    y: Math.max(0, goniometerLabels.cyCell - goniometerLabels.diagDy)
                    text: "R"
                    color: Theme.text
                    dim: true
                }
                Text {
                    visible: goniometerLabels.leftEdge >= 1
                    x: goniometerLabels.wideSideMargins ? Math.max(0, goniometerLabels.leftEdge - 3) : Math.max(0, goniometerLabels.leftEdge - 2)
                    y: goniometerLabels.cyCell
                    text: goniometerLabels.wideSideMargins ? "-S" : "S"
                    color: Theme.text
                    dim: true
                }
                Text {
                    visible: goniometerLabels.rightEdge + 1 < goniometerLabels.width
                    x: goniometerLabels.wideSideMargins ? Math.min(goniometerLabels.width - 2, goniometerLabels.rightEdge + 2) : Math.min(goniometerLabels.width - 1, goniometerLabels.rightEdge + 1)
                    y: goniometerLabels.cyCell
                    text: goniometerLabels.wideSideMargins ? "+S" : "S"
                    color: Theme.text
                    dim: true
                }
            }

            // Mode 5: Synced Local .lrc Lyrics
            LyricsView {
                visible: visDeck.visMode === 5
                anchors.fill: parent
                engine: visDeck.engine
            }

            // Mode 6: Album Art & Track Technical Inspector
            AlbumArtTile {
                visible: visDeck.visMode === 6
                anchors.fill: parent
                engine: visDeck.engine
            }
        }
    }
}
