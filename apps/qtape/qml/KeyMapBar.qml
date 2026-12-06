pragma ComponentBehavior: Bound
import QmlTui

// One-row footer listing the non-redundant qtape shortcuts.
Rectangle {
    id: bar

    required property AudioEngine engine
    property bool showMainDeck: true
    property bool showPlaylist: true
    property bool showSpectrum: true
    property bool showVisualizer: true
    property bool showEq: false
    property bool shadeMode: false
    property int visMode: 0
    property bool blendOverlaps: false

    readonly property bool compact: width < 108
    readonly property bool tiny: width < 84

    height: 1
    color: Theme.barBackground

    Row {
        anchors.centerIn: parent
        spacing: bar.compact ? 1 : 2

        KeyHint {
            key: "SPC"
            label: bar.engine.playing ? "Pause" : "Play"
            active: !bar.engine.playing
            activeColor: Theme.warning
        }
        KeyHint {
            key: "L"
            label: "Browse"
            activeColor: Theme.header
        }
        KeyHint {
            key: "J"
            label: "Find"
            activeColor: Theme.accent
        }
        KeyHint {
            key: "0"
            label: "Shade"
            active: bar.shadeMode
            activeColor: Theme.titleBarGold
        }
        KeyHint {
            visible: !bar.tiny
            key: "1-5"
            label: bar.showEq ? "EQ+" : "Decks"
            active: bar.showEq
            activeColor: Theme.accent
        }
        KeyHint {
            visible: bar.showVisualizer && !bar.shadeMode
            key: "W"
            label: ["Stereo", "Glow", "Radial", "XY", "SpecG", "Lyrics", "Art"][bar.visMode] || "Stereo"
            active: bar.visMode !== 0
            activeColor: Theme.scopeAccent
        }
        KeyHint {
            visible: !bar.tiny && bar.showVisualizer && !bar.shadeMode
            key: "A"
            label: "Blend"
            active: bar.blendOverlaps
            activeColor: Theme.scopeRight
        }
        KeyHint {
            visible: !bar.tiny
            key: "K"
            label: "Skin"
            active: Theme.skinIndex !== 0
            activeColor: Theme.titleBarGold
        }
        KeyHint {
            visible: !bar.tiny
            key: "?"
            label: "Help"
            activeColor: Theme.subtle
        }
        KeyHint {
            key: "Q"
            label: "Quit"
            activeColor: Theme.accent
        }
    }
}
