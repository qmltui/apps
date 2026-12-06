pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Winamp-inspired 10-band real-time PCM Graphic Equalizer deck (toggled with 5).
// Supports click-to-set and scroll-wheel ±1 dB on Preamp and every ISO band
// (60 Hz .. 16 kHz), preset cycling, bypass toggle, and keyboard arrow control.
Item {
    id: eqDeck

    required property AudioEngine engine
    property int selectedBand: 0 // -1 = Preamp, 0..9 = 10 EQ bands

    readonly property var bandGains: engine.eqBandGains
    readonly property var bandLabels: engine.eqBandLabels

    function dbForBand(band: int): real {
        if (band < 0)
            return eqDeck.engine.eqPreampDb;
        const gains = eqDeck.bandGains;
        return (gains && band < gains.length) ? Number(gains[band]) : 0.0;
    }

    function formatDb(db: real): string {
        const rounded = Math.round(db);
        if (rounded > 0)
            return "+" + String(rounded);
        return String(rounded);
    }

    function barGlyphForRow(db: real, rowIdx: int, totalRows: int): string {
        // Maps -12..+12 dB onto 0..totalRows vertical fill from bottom
        const norm = Math.max(0.0, Math.min(1.0, (db + 12.0) / 24.0));
        const rowFromBottom = totalRows - 1 - rowIdx;
        const fill = norm * totalRows - rowFromBottom;
        const midRow = Math.floor(totalRows / 2);
        if (fill >= 1.0)
            return "█";
        if (fill > 0.0)
            return Theme.blockGlyphs[Math.max(1, Math.min(8, Math.round(fill * 8)))];
        return rowFromBottom === midRow ? "─" : "·";
    }

    function setBandFromClick(band: int, clickY: int, totalRows: int) {
        if (totalRows <= 1)
            return;
        const ratio = 1.0 - Math.max(0.0, Math.min(1.0, clickY / (totalRows - 1)));
        const db = Math.round((ratio * 24.0 - 12.0) * 2.0) / 2.0;
        if (band < 0)
            eqDeck.engine.eqPreampDb = db;
        else
            eqDeck.engine.setEqBandGain(band, db);
    }

    focusPolicy: Qt.StrongFocus

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Left) {
            eqDeck.selectedBand = Math.max(-1, eqDeck.selectedBand - 1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Right) {
            eqDeck.selectedBand = Math.min(9, eqDeck.selectedBand + 1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Up) {
            if (eqDeck.selectedBand < 0)
                eqDeck.engine.adjustEqPreamp(1.0);
            else
                eqDeck.engine.adjustEqBandGain(eqDeck.selectedBand, 1.0);
            event.accepted = true;
        } else if (event.key === Qt.Key_Down) {
            if (eqDeck.selectedBand < 0)
                eqDeck.engine.adjustEqPreamp(-1.0);
            else
                eqDeck.engine.adjustEqBandGain(eqDeck.selectedBand, -1.0);
            event.accepted = true;
        }
    }

    Column {
        id: eqInner
        anchors.fill: parent
        anchors.leftMargin: 1
        anchors.rightMargin: 1
        spacing: 0

        readonly property int sliderRows: Math.max(2, height - 3)
        readonly property int colPitch: width >= 48 ? 4 : 3

        // Header Row: Title + ON/OFF + Preset + Flat Reset
        Item {
            width: parent.width
            height: 1

            Row {
                anchors.left: parent.left
                spacing: 1

                Text {
                    text: eqDeck.activeFocus ? "▸ EQ" : "EQ"
                    color: eqDeck.activeFocus ? Theme.accent : Theme.header
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: eqDeck.forceActiveFocus()
                    }
                }
                Text {
                    text: eqDeck.engine.eqEnabled ? " ON " : " OFF "
                    reversed: eqDeck.engine.eqEnabled
                    bold: true
                    color: eqDeck.engine.eqEnabled ? Theme.ledGreen : Theme.muted
                    MouseArea {
                        anchors.fill: parent
                        onClicked: eqDeck.engine.toggleEq()
                    }
                }
            }

            Row {
                anchors.right: parent.right
                spacing: 1

                Text {
                    text: "[" + eqDeck.engine.eqPresetName + "]"
                    color: Theme.titleBarGold
                    bold: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: eqDeck.engine.cycleEqPreset()
                    }
                }
                Text {
                    text: "flat"
                    color: Theme.text
                    dim: true
                    MouseArea {
                        anchors.fill: parent
                        onClicked: eqDeck.engine.resetEq()
                    }
                }
            }
        }

        // Slider Columns: Preamp + 10 ISO Frequency Bands (centered cleanly)
        Row {
            id: bandsRow
            anchors.horizontalCenter: parent.horizontalCenter
            height: eqInner.sliderRows + 2
            spacing: 0

            // Preamp column
            Column {
                id: preampCol
                width: eqInner.colPitch + 1
                height: parent.height
                spacing: 0

                Text {
                    width: parent.width
                    height: 1
                    text: eqDeck.formatDb(eqDeck.engine.eqPreampDb).padStart(3, " ")
                    color: eqDeck.selectedBand === -1 && eqDeck.activeFocus ? Theme.titleBarGold : Theme.text
                    dim: !(eqDeck.selectedBand === -1 && eqDeck.activeFocus)
                }

                Item {
                    id: preBarArea
                    width: parent.width
                    height: eqInner.sliderRows

                    Column {
                        anchors.fill: parent
                        spacing: 0
                        Repeater {
                            model: eqInner.sliderRows
                            delegate: Text {
                                required property int index
                                height: 1
                                text: " " + eqDeck.barGlyphForRow(eqDeck.engine.eqPreampDb, index, eqInner.sliderRows) + " "
                                color: eqDeck.engine.eqEnabled ? Theme.titleBarGold : Theme.muted
                                bold: eqDeck.engine.eqEnabled
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: event => {
                            eqDeck.selectedBand = -1;
                            eqDeck.forceActiveFocus();
                            eqDeck.setBandFromClick(-1, event.y, eqInner.sliderRows);
                        }
                        onWheel: event => {
                            eqDeck.selectedBand = -1;
                            eqDeck.engine.adjustEqPreamp(event.wheelDeltaY > 0 ? 1.0 : -1.0);
                        }
                    }
                }

                Text {
                    width: parent.width
                    height: 1
                    text: "PRE"
                    color: Theme.header
                    bold: eqDeck.selectedBand === -1 && eqDeck.activeFocus
                }
            }

            // 10 ISO Bands
            Repeater {
                model: 10

                delegate: Column {
                    id: bandCol

                    required property int index
                    readonly property real gainDb: eqDeck.dbForBand(bandCol.index)
                    readonly property string freqLabel: (eqDeck.bandLabels && bandCol.index < eqDeck.bandLabels.length) ? String(eqDeck.bandLabels[bandCol.index]) : ""
                    readonly property bool focusedBand: eqDeck.activeFocus && eqDeck.selectedBand === bandCol.index

                    width: eqInner.colPitch
                    height: bandsRow.height
                    spacing: 0

                    Text {
                        width: parent.width
                        height: 1
                        text: eqDeck.formatDb(bandCol.gainDb).padStart(3, " ")
                        color: bandCol.focusedBand ? Theme.titleBarGold : Math.abs(bandCol.gainDb) > 0.4 ? Theme.subtle : Theme.text
                        dim: !bandCol.focusedBand && Math.abs(bandCol.gainDb) <= 0.4
                    }

                    Item {
                        width: parent.width
                        height: eqInner.sliderRows

                        Column {
                            anchors.fill: parent
                            spacing: 0
                            Repeater {
                                model: eqInner.sliderRows
                                delegate: Text {
                                    required property int index
                                    readonly property bool aboveZero: (eqInner.sliderRows - 1 - index) > Math.floor(eqInner.sliderRows / 2)
                                    height: 1
                                    text: " " + eqDeck.barGlyphForRow(bandCol.gainDb, index, eqInner.sliderRows) + " "
                                    color: !eqDeck.engine.eqEnabled ? Theme.muted : bandCol.gainDb > 6.0 && aboveZero ? Theme.secondary : bandCol.gainDb > 0.5 && aboveZero ? Theme.mid : Theme.accent
                                    bold: eqDeck.engine.eqEnabled
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: event => {
                                eqDeck.selectedBand = bandCol.index;
                                eqDeck.forceActiveFocus();
                                eqDeck.setBandFromClick(bandCol.index, event.y, eqInner.sliderRows);
                            }
                            onWheel: event => {
                                eqDeck.selectedBand = bandCol.index;
                                eqDeck.engine.adjustEqBandGain(bandCol.index, event.wheelDeltaY > 0 ? 1.0 : -1.0);
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        height: 1
                        text: bandCol.freqLabel.padStart(3, " ")
                        color: bandCol.focusedBand ? Theme.accent : Theme.text
                        dim: !bandCol.focusedBand
                        bold: bandCol.focusedBand
                    }
                }
            }
        }
    }
}
