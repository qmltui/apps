pragma ComponentBehavior: Bound
import QtQml
import QmlTui
import QmlTui.Controls

// Winamp-inspired 3-row Shade Mode strip designed for bottom tmux / zellij splits.
// Adapts smoothly down to 60x3 terminals while preserving seek, volume, transport,
// mini-spectrum, and quick toggle back to full workspace.
Rectangle {
    id: shade

    required property AudioEngine engine
    property bool timeRemaining: false
    property int marqueeOffset: 0

    readonly property string playGlyph: engine.playing ? "▶" : (engine.stopped ? "■" : "⏸")
    readonly property string playColor: engine.playing ? Theme.playing : (engine.stopped ? Theme.muted : Theme.warning)
    readonly property string clockText: {
        if (engine.liveStream)
            return "LIVE " + engine.formatTime(engine.displayPosition);
        const pos = engine.displayPosition;
        const dur = engine.displayDuration;
        if (timeRemaining && dur > 0)
            return "-" + engine.formatTime(Math.max(0, dur - pos)) + "/" + engine.formatTime(dur);
        return engine.formatTime(pos) + (dur > 0 ? ("/" + engine.formatTime(dur)) : "");
    }
    readonly property string volLabel: engine.muted ? "MUTE" : ("VOL " + String(Math.round(engine.volume * 100)).padStart(3, " ") + "%")

    signal exitShadeRequested
    signal openLoadDialogRequested
    signal openJumpDialogRequested

    function miniSpec(cols: int): string {
        if (cols <= 0)
            return "";
        const levels = shade.engine.bandLevels;
        const count = levels ? levels.length : 0;
        if (count === 0 || !shade.engine.playing)
            return "▁".repeat(cols);
        let out = "";
        for (let i = 0; i < cols; ++i) {
            const idx = Math.min(count - 1, Math.floor((i * count) / cols));
            const lvl = levels[idx] || 0.0;
            const g = Math.max(1, Math.min(8, Math.round(lvl * 8)));
            out += Theme.blockGlyphs[g];
        }
        return out;
    }

    height: Math.min(3, parent ? parent.height : 3)
    color: Theme.panel
    border.style: Border.None

    Timer {
        interval: 200
        running: shade.visible && shade.engine.playing
        repeat: true
        onTriggered: shade.marqueeOffset = (shade.marqueeOffset + 1) % 4096
    }

    Column {
        anchors.fill: parent
        anchors.leftMargin: 1
        anchors.rightMargin: 1
        spacing: 0

        // Row 0: Brand + Source + Play Glyph + Scrolling Track + Clock + Volume
        Item {
            id: row0
            width: parent.width
            height: 1

            readonly property int rightCols: rightMeta.implicitWidth + 2
            readonly property int leftCols: leftBadge.implicitWidth + 1
            readonly property int marqueeCols: Math.max(6, width - leftCols - rightCols)

            Row {
                id: leftBadge
                anchors.left: parent.left
                spacing: 1

                Text {
                    text: "⚡QTAPE"
                    color: Theme.titleBarGold
                    bold: true
                }
                Text {
                    text: " " + shade.engine.sourceName + " "
                    reversed: true
                    bold: true
                    color: shade.engine.source === AudioEngine.File ? Theme.fileSource : shade.engine.source === AudioEngine.Demo ? Theme.ledGreen : Theme.muted
                }
                Text {
                    text: shade.playGlyph
                    color: shade.playColor
                    bold: true
                }
            }

            Text {
                x: row0.leftCols
                width: row0.marqueeCols
                text: Theme.marqueeSlice(shade.engine.marqueeString, shade.marqueeOffset, row0.marqueeCols)
                color: Theme.ledGreen
                bold: true
            }

            Row {
                id: rightMeta
                anchors.right: parent.right
                spacing: 2

                Text {
                    text: shade.clockText
                    color: Theme.ledGreen
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.timeRemaining = !shade.timeRemaining
                    }
                }
                Text {
                    text: shade.volLabel
                    color: shade.engine.muted ? Theme.hot : Theme.text
                    bold: shade.engine.muted
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.toggleMute()
                        onWheel: event => {
                            shade.engine.adjustVolume(event.wheelDeltaY > 0 ? 0.05 : -0.05);
                        }
                    }
                }
            }
        }

        // Row 1: Interactive Seek Bar + Live Mini-Spectrum
        Item {
            id: row1
            visible: shade.height >= 2
            width: parent.width
            height: 1

            readonly property int specCols: width >= 72 ? 16 : (width >= 56 ? 10 : 0)
            readonly property int barCols: Math.max(8, width - (specCols > 0 ? specCols + 2 : 0))

            ProgressBar {
                id: shadeSeek
                anchors.left: parent.left
                width: row1.barCols
                value: shade.engine.liveStream ? 1 : shade.engine.displayPosition
                from: 0
                to: shade.engine.liveStream ? 1 : Math.max(1, shade.engine.displayDuration)
                style: "line"
                color: shade.engine.liveStream ? Theme.hot : Theme.titleBarGold
                trackColor: Theme.dim

                MouseArea {
                    anchors.fill: parent
                    onClicked: event => {
                        if (shadeSeek.width > 0 && !shade.engine.liveStream)
                            shade.engine.seekToRatio(Math.max(0.0, Math.min(1.0, event.x / shadeSeek.width)));
                    }
                    onWheel: event => {
                        if (!shade.engine.liveStream)
                            shade.engine.seekTrack(event.wheelDeltaY > 0 ? 5000 : -5000);
                    }
                }
            }

            Text {
                visible: row1.specCols > 0
                anchors.right: parent.right
                text: shade.miniSpec(row1.specCols)
                color: Theme.ledGreen
                bold: true
            }
        }

        // Row 2: Compact Transport, Modes & Full-View Toggle
        Item {
            id: row2
            visible: shade.height >= 3
            width: parent.width
            height: 1

            Row {
                anchors.left: parent.left
                spacing: 1

                Text {
                    text: "[|◀]"
                    color: Theme.text
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.previousTrack()
                    }
                }
                Text {
                    text: shade.engine.playing ? "[⏸]" : "[▶]"
                    color: shade.engine.playing ? Theme.warning : Theme.ledGreen
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.togglePlayback()
                    }
                }
                Text {
                    text: "[■]"
                    color: shade.engine.stopped ? Theme.secondary : Theme.text
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.stop()
                    }
                }
                Text {
                    text: "[▶|]"
                    color: Theme.text
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.nextTrack()
                    }
                }
                Text {
                    text: " SHUF "
                    reversed: shade.engine.shuffle
                    bold: true
                    color: shade.engine.shuffle ? Theme.ledGreen : Theme.muted
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.toggleShuffle()
                    }
                }
                Text {
                    text: shade.engine.repeatMode === AudioEngine.RepeatMode.One ? " REP1 " : " REP "
                    reversed: shade.engine.repeatMode !== AudioEngine.RepeatMode.Off
                    bold: true
                    color: shade.engine.repeatMode === AudioEngine.RepeatMode.One ? Theme.warning : (shade.engine.repeatMode === AudioEngine.RepeatMode.All ? Theme.ledGreen : Theme.muted)
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.engine.cycleRepeatMode()
                    }
                }
                Text {
                    visible: Math.abs(shade.engine.playbackRate - 1.0) > 0.01
                    text: shade.engine.playbackRate.toFixed(2) + "x"
                    color: Theme.titleBarGold
                    bold: true
                }
            }

            Row {
                anchors.right: parent.right
                spacing: 2

                Text {
                    visible: row2.width >= 66
                    text: "J Find"
                    color: Theme.accent
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.openJumpDialogRequested()
                    }
                }
                Text {
                    text: "L Load"
                    color: Theme.header
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.openLoadDialogRequested()
                    }
                }
                Text {
                    text: "[0 Full]"
                    color: Theme.titleBarGold
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: shade.exitShadeRequested()
                    }
                }
            }
        }
    }
}
