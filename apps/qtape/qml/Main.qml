pragma ComponentBehavior: Bound
import QtQml
import QmlTui

// Composition root for qtape: owns AudioEngine, SessionState, view toggles,
// keyboard bindings, 3-row Shade Mode (0), and the Hybrid Winamp Studio Stack:
//   Left Column:  Classic 8-Row MainDeck (1) + 10-Band EqDeck (5) + PlaylistDeck (2)
//   Right Column: SpectrumDeck + LUFS/Phase (3) ─── Visualizer / Lyrics / Art Wing (4)
Terminal {
    id: root

    property bool showMainDeck: true
    property bool showPlaylist: true
    property bool showSpectrum: true
    property bool showVisualizer: true
    property bool showEq: false
    property bool shadeMode: false
    property bool blendOverlaps: false
    property int visMode: 0 // 0=Stereo, 1=Phosphor, 2=Radial, 3=XY, 4=SpecG, 5=Lyrics, 6=Art
    property string lastBrowseDir: ""

    readonly property int visModeCount: 7
    readonly property bool hasLeftColumn: showMainDeck || showEq || showPlaylist
    readonly property bool hasRightColumn: showSpectrum || showVisualizer
    readonly property bool bothColumnsVisible: hasLeftColumn && hasRightColumn
    readonly property bool bothRightVisible: showSpectrum && showVisualizer
    readonly property bool anyDeckVisible: hasLeftColumn || hasRightColumn
    readonly property bool anyModalOpen: addTrackDialog.visible || jumpDialog.visible || helpDialog.visible

    function persistSession() {
        if (!sessionState.enabled)
            return;
        sessionState.save({
            "volume": audioEngine.volume,
            "muted": audioEngine.muted,
            "balance": audioEngine.balance,
            "shuffle": audioEngine.shuffle,
            "repeatMode": audioEngine.repeatMode,
            "playbackRate": audioEngine.playbackRate,
            "skinIndex": Theme.skinIndex,
            "showMainDeck": root.showMainDeck,
            "showPlaylist": root.showPlaylist,
            "showSpectrum": root.showSpectrum,
            "showVisualizer": root.showVisualizer,
            "showEq": root.showEq,
            "eqEnabled": audioEngine.eqEnabled,
            "eqPreampDb": audioEngine.eqPreampDb,
            "eqPresetIndex": audioEngine.eqPresetIndex,
            "eqBandGains": audioEngine.eqBandGains,
            "shadeMode": root.shadeMode,
            "visMode": root.visMode,
            "blendOverlaps": root.blendOverlaps,
            "timeRemaining": mainDeck.timeRemaining,
            "lastBrowseDir": root.lastBrowseDir,
            "lastPlaylist": audioEngine.playlistPaths(),
            "lastTrackIndex": audioEngine.currentPlaylistIndex
        });
    }

    function quitCleanly() {
        root.persistSession();
        Qt.quit();
    }

    title: "QTAPE // TERMINAL AUDIO DECK & STUDIO MONITOR"
    color: Theme.background
    focus: true

    AudioEngine {
        id: audioEngine
    }

    SessionState {
        id: sessionState
    }

    Component.onCompleted: {
        sessionState.enabled = !(cliOptions.noState === true);

        // Restore persisted user preferences before applying CLI overrides
        if (sessionState.enabled) {
            const saved = sessionState.load();
            if (saved.volume !== undefined)
                audioEngine.volume = Number(saved.volume);
            if (saved.muted !== undefined)
                audioEngine.muted = (saved.muted === true || saved.muted === "true");
            if (saved.balance !== undefined)
                audioEngine.balance = Number(saved.balance);
            if (saved.shuffle !== undefined)
                audioEngine.shuffle = (saved.shuffle === true || saved.shuffle === "true");
            if (saved.repeatMode !== undefined)
                audioEngine.repeatMode = Number(saved.repeatMode);
            if (saved.playbackRate !== undefined)
                audioEngine.playbackRate = Number(saved.playbackRate);
            if (saved.skinIndex !== undefined)
                Theme.skinIndex = Math.max(0, Math.min(Theme.skinCount - 1, Number(saved.skinIndex)));
            if (saved.showMainDeck !== undefined)
                root.showMainDeck = (saved.showMainDeck === true || saved.showMainDeck === "true");
            if (saved.showPlaylist !== undefined)
                root.showPlaylist = (saved.showPlaylist === true || saved.showPlaylist === "true");
            if (saved.showSpectrum !== undefined)
                root.showSpectrum = (saved.showSpectrum === true || saved.showSpectrum === "true");
            if (saved.showVisualizer !== undefined)
                root.showVisualizer = (saved.showVisualizer === true || saved.showVisualizer === "true");
            if (saved.showEq !== undefined)
                root.showEq = (saved.showEq === true || saved.showEq === "true");
            if (saved.eqEnabled !== undefined)
                audioEngine.eqEnabled = (saved.eqEnabled === true || saved.eqEnabled === "true");
            if (saved.eqPresetIndex !== undefined && Number(saved.eqPresetIndex) >= 0)
                audioEngine.applyEqPreset(Number(saved.eqPresetIndex));
            else if (saved.eqBandGains && saved.eqBandGains.length === 10)
                audioEngine.loadEqGains(saved.eqBandGains);
            if (saved.eqPreampDb !== undefined)
                audioEngine.eqPreampDb = Number(saved.eqPreampDb);
            if (saved.shadeMode !== undefined)
                root.shadeMode = (saved.shadeMode === true || saved.shadeMode === "true");
            if (saved.visMode !== undefined)
                root.visMode = Math.max(0, Math.min(root.visModeCount - 1, Number(saved.visMode)));
            if (saved.blendOverlaps !== undefined)
                root.blendOverlaps = (saved.blendOverlaps === true || saved.blendOverlaps === "true");
            if (saved.timeRemaining !== undefined)
                mainDeck.timeRemaining = (saved.timeRemaining === true || saved.timeRemaining === "true");
            if (saved.lastBrowseDir !== undefined)
                root.lastBrowseDir = String(saved.lastBrowseDir);
            if ((!cliOptions.inputs || cliOptions.inputs.length === 0) && !cliOptions.demo && !cliOptions.idle && !cliOptions.monitor && saved.lastPlaylist && saved.lastPlaylist.length > 0 && audioEngine.multimediaAvailable) {
                audioEngine.loadPlaylist(saved.lastPlaylist);
                if (saved.lastTrackIndex !== undefined && Number(saved.lastTrackIndex) > 0)
                    audioEngine.playTrackAt(Number(saved.lastTrackIndex));
                audioEngine.pause();
            }
        }

        // Apply explicit CLI overrides
        if (cliOptions.volume !== undefined && cliOptions.volume >= 0)
            audioEngine.volume = cliOptions.volume;
        if (cliOptions.skin && cliOptions.skin.length > 0)
            Theme.setSkinByName(cliOptions.skin);
        if (cliOptions.shade === true)
            root.shadeMode = true;

        if (cliOptions.monitor === true)
            audioEngine.useMonitorByName(cliOptions.monitorDevice || "");
        else if (cliOptions.inputs && cliOptions.inputs.length > 0 && !cliOptions.demo)
            audioEngine.loadPlaylist(cliOptions.inputs);
        else if (cliOptions.demo)
            audioEngine.useDemo();
    }

    Component.onDestruction: {
        root.persistSession();
    }

    Keys.onPressed: event => {
        if (root.anyModalOpen)
            return;

        let handled = true;
        const ctrl = Boolean(event.modifiers & Qt.ControlModifier);
        const alt = Boolean(event.modifiers & Qt.AltModifier);
        const shift = Boolean(event.modifiers & Qt.ShiftModifier);

        if (ctrl && event.key === Qt.Key_S) {
            const ok = audioEngine.savePlaylistToFile("qtape.m3u8");
            mainDeck.flashAction(ok ? "SAVED PLAYLIST: qtape.m3u8" : "SAVE FAILED");
            event.accepted = true;
            return;
        }

        switch (event.key) {
        case Qt.Key_Escape:
            root.quitCleanly();
            break;
        case Qt.Key_Space:
            audioEngine.togglePlayback();
            break;
        case Qt.Key_Left:
            {
                const step = shift ? -30000 : -5000;
                const nextPos = audioEngine.displayPosition + step;
                audioEngine.seekTrack(step);
                mainDeck.flashSeek(nextPos);
                break;
            }
        case Qt.Key_Right:
            {
                const step = shift ? 30000 : 5000;
                const nextPos = audioEngine.displayPosition + step;
                audioEngine.seekTrack(step);
                mainDeck.flashSeek(nextPos);
                break;
            }
        case Qt.Key_Up:
            if (alt) {
                if (audioEngine.moveSelectedTrack(-1))
                    mainDeck.flashAction("TRACK MOVED UP");
            } else {
                audioEngine.moveSelection(-1);
            }
            break;
        case Qt.Key_Down:
            if (alt) {
                if (audioEngine.moveSelectedTrack(1))
                    mainDeck.flashAction("TRACK MOVED DOWN");
            } else {
                audioEngine.moveSelection(1);
            }
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
            audioEngine.playSelectedTrack();
            break;
        case Qt.Key_Delete:
        case Qt.Key_Backspace:
            audioEngine.removeSelectedTrack();
            break;
        default:
            switch (event.text ? event.text.toLowerCase() : "") {
            case "q":
                root.quitCleanly();
                break;
            case " ":
            case "c":
                audioEngine.togglePlayback();
                break;
            case "x":
                audioEngine.play();
                break;
            case "v":
                audioEngine.stop();
                break;
            case "z":
            case "p":
                audioEngine.previousTrack();
                break;
            case "b":
            case "n":
                audioEngine.nextTrack();
                break;
            case "m":
                audioEngine.toggleMute();
                mainDeck.flashVolume();
                break;
            case "s":
                audioEngine.toggleShuffle();
                mainDeck.flashAction(audioEngine.shuffle ? "SHUFFLE: ON" : "SHUFFLE: OFF");
                break;
            case "r":
                audioEngine.cycleRepeatMode();
                mainDeck.flashAction("REPEAT: " + audioEngine.repeatModeLabel);
                break;
            case "e":
                audioEngine.enqueueSelectedTrack();
                mainDeck.flashAction("QUEUE UPDATED (" + String(audioEngine.queueCount) + ")");
                break;
            case "l":
                addTrackDialog.open();
                break;
            case "j":
            case "/":
                jumpDialog.open();
                break;
            case "h":
            case "?":
                helpDialog.open();
                break;
            case "t":
                mainDeck.timeRemaining = !mainDeck.timeRemaining;
                mainDeck.flashAction(mainDeck.timeRemaining ? "TIME DISPLAY: REMAINING" : "TIME DISPLAY: ELAPSED");
                break;
            case "0":
                root.shadeMode = !root.shadeMode;
                break;
            case "1":
                root.shadeMode = false;
                root.showMainDeck = !root.showMainDeck;
                break;
            case "2":
                root.shadeMode = false;
                root.showPlaylist = !root.showPlaylist;
                break;
            case "3":
                root.shadeMode = false;
                root.showSpectrum = !root.showSpectrum;
                break;
            case "4":
                root.shadeMode = false;
                root.showVisualizer = !root.showVisualizer;
                break;
            case "5":
                root.shadeMode = false;
                root.showEq = !root.showEq;
                mainDeck.flashAction(root.showEq ? ("EQ DECK: " + audioEngine.eqPresetName) : "EQ DECK: HIDDEN");
                break;
            case "y":
                audioEngine.cycleEqPreset();
                mainDeck.flashAction("EQ PRESET: " + audioEngine.eqPresetName);
                break;
            case "w":
                root.visMode = (root.visMode + 1) % root.visModeCount;
                break;
            case "f":
                audioEngine.toggleScopeFreeze();
                mainDeck.flashAction(audioEngine.scopeFrozen ? "SCOPE: FROZEN (HOLD)" : "SCOPE: LIVE");
                break;
            case "g":
                audioEngine.toggleScopeMidSide();
                mainDeck.flashAction(audioEngine.scopeMidSide ? "SCOPE: MID / SIDE" : "SCOPE: LEFT / RIGHT");
                break;
            case "i":
                audioEngine.setLoopPointA();
                mainDeck.flashAction("LOOP A: " + audioEngine.formatTime(audioEngine.loopStartMs));
                break;
            case "o":
                audioEngine.setLoopPointB();
                if (audioEngine.abLoopActive)
                    mainDeck.flashAction("LOOP A⇄B: " + audioEngine.formatTime(audioEngine.loopStartMs) + "-" + audioEngine.formatTime(audioEngine.loopEndMs));
                else
                    mainDeck.flashAction("LOOP B MUST BE AFTER A");
                break;
            case "u":
                audioEngine.clearAbLoop();
                mainDeck.flashAction("A-B LOOP: CLEARED");
                break;
            case "{":
                audioEngine.stepScopeTimebase(-1);
                mainDeck.flashAction("SCOPE TIMEBASE: " + audioEngine.scopeTimebaseLabel);
                break;
            case "}":
                audioEngine.stepScopeTimebase(1);
                mainDeck.flashAction("SCOPE TIMEBASE: " + audioEngine.scopeTimebaseLabel);
                break;
            case "a":
                root.blendOverlaps = !root.blendOverlaps;
                break;
            case "k":
                Theme.nextSkin();
                mainDeck.flashAction("SKIN: " + Theme.skinName);
                break;
            case "+":
            case "=":
                audioEngine.adjustVolume(0.05);
                mainDeck.flashVolume();
                break;
            case "-":
                audioEngine.adjustVolume(-0.05);
                mainDeck.flashVolume();
                break;
            case ",":
            case "<":
                audioEngine.adjustBalance(-0.1);
                mainDeck.flashBalance();
                break;
            case ".":
            case ">":
                audioEngine.adjustBalance(0.1);
                mainDeck.flashBalance();
                break;
            case ";":
                audioEngine.adjustPlaybackRate(-0.1);
                mainDeck.flashSpeed();
                break;
            case "'":
                audioEngine.adjustPlaybackRate(0.1);
                mainDeck.flashSpeed();
                break;
            case "\\":
                audioEngine.resetPlaybackRate();
                mainDeck.flashSpeed();
                break;
            case "[":
                audioEngine.stepScopeLowPass(-1);
                mainDeck.flashAction("SCOPE LPF: " + audioEngine.scopeLowPassLabel);
                break;
            case "]":
                audioEngine.stepScopeLowPass(1);
                mainDeck.flashAction("SCOPE LPF: " + audioEngine.scopeLowPassLabel);
                break;
            default:
                handled = false;
            }
        }
        event.accepted = handled;
    }

    // ==========================================
    // SHADE MODE (3-ROW COMPACT STRIP)
    // ==========================================
    ShadeBar {
        id: shadeBar
        visible: root.shadeMode
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        engine: audioEngine
        timeRemaining: mainDeck.timeRemaining
        onExitShadeRequested: root.shadeMode = false
        onOpenLoadDialogRequested: addTrackDialog.open()
        onOpenJumpDialogRequested: jumpDialog.open()
    }

    // ==========================================
    // HYBRID WINAMP STACK + HAIRLINE VISUALIZERS
    // ==========================================
    Item {
        id: workspace
        visible: !root.shadeMode
        anchors.top: parent.top
        anchors.bottom: footer.top
        anchors.left: parent.left
        anchors.right: parent.right

        readonly property int leftPaneWidth: !root.hasLeftColumn ? 0 : (!root.hasRightColumn ? Math.min(width, 60) : Math.max(44, Math.min(58, Math.min(width - 36, Math.floor((width - 1) * 0.49)))))
        readonly property int rightPaneWidth: !root.hasRightColumn ? 0 : (width - leftPaneWidth - (root.bothColumnsVisible ? 1 : 0))
        readonly property int specPaneHeight: !root.showSpectrum ? 0 : (!root.showVisualizer ? height : Math.min(12, Math.max(6, Math.floor((height - 1) * 0.36))))
        readonly property int visPaneHeight: !root.showVisualizer ? 0 : (height - specPaneHeight - (root.bothRightVisible ? 1 : 0))

        Row {
            visible: root.anyDeckVisible
            x: root.hasRightColumn ? 0 : Math.max(0, Math.floor((workspace.width - workspace.leftPaneWidth) / 2))
            width: root.hasRightColumn ? workspace.width : workspace.leftPaneWidth
            height: workspace.height
            spacing: 0

            // LEFT COLUMN: Classic 8-Row Head Unit + Optional 10-Band EQ + Playlist Pane
            Item {
                id: leftColumn
                visible: root.hasLeftColumn
                width: workspace.leftPaneWidth
                height: parent.height

                readonly property int deckHeight: root.showMainDeck ? Math.min(8, height) : 0
                readonly property int eqDividerHeight: (root.showEq && root.showPlaylist) ? 1 : 0
                readonly property int eqHeight: !root.showEq ? 0 : (!root.showPlaylist ? Math.max(6, height - deckHeight) : Math.min(8, Math.max(6, Math.floor((height - deckHeight) * 0.36))))
                readonly property int playlistHeight: root.showPlaylist ? Math.max(0, height - deckHeight - eqHeight - eqDividerHeight) : 0
                readonly property int deckInset: root.bothColumnsVisible ? 1 : 0

                MainDeck {
                    id: mainDeck
                    visible: root.showMainDeck
                    x: leftColumn.deckInset
                    y: (root.showPlaylist || root.showEq) ? 0 : Math.max(0, Math.floor((leftColumn.height - leftColumn.deckHeight) / 2))
                    width: Math.max(0, leftColumn.width - leftColumn.deckInset * 2)
                    height: leftColumn.deckHeight
                    engine: audioEngine
                    showPlaylist: root.showPlaylist
                    showSpectrum: root.showSpectrum
                    showVisualizer: root.showVisualizer
                    showEq: root.showEq
                    onTogglePlaylistRequested: root.showPlaylist = !root.showPlaylist
                    onToggleSpectrumRequested: root.showSpectrum = !root.showSpectrum
                    onToggleVisualizerRequested: root.showVisualizer = !root.showVisualizer
                    onToggleEqRequested: root.showEq = !root.showEq
                    onToggleShadeRequested: root.shadeMode = true
                    onOpenLoadDialogRequested: addTrackDialog.open()
                }

                EqDeck {
                    id: eqDeck
                    visible: root.showEq
                    x: 0
                    y: leftColumn.deckHeight
                    width: leftColumn.width
                    height: leftColumn.eqHeight
                    engine: audioEngine
                }

                Text {
                    visible: root.showEq && root.showPlaylist
                    x: 1
                    y: leftColumn.deckHeight + leftColumn.eqHeight
                    width: Math.max(0, leftColumn.width - 2)
                    height: 1
                    color: Theme.border
                    dim: true
                    text: "─".repeat(Math.max(0, leftColumn.width - 2))
                }

                PlaylistDeck {
                    id: playlistDeck
                    visible: root.showPlaylist
                    x: 0
                    y: leftColumn.deckHeight + leftColumn.eqHeight + leftColumn.eqDividerHeight
                    width: leftColumn.width
                    height: leftColumn.playlistHeight
                    engine: audioEngine
                    onOpenLoadDialogRequested: addTrackDialog.open()
                    onOpenJumpDialogRequested: jumpDialog.open()
                }
            }

            // Single dimmed vertical hairline divider (with ├ junction when right column is split)
            Text {
                visible: root.bothColumnsVisible
                width: 1
                height: parent.height
                color: Theme.border
                dim: true
                text: root.bothRightVisible ? (("│\n").repeat(Math.max(1, workspace.specPaneHeight)) + "├\n" + ("│\n").repeat(Math.max(1, workspace.visPaneHeight))) : ("│\n").repeat(Math.max(1, parent.height))
            }

            // RIGHT COLUMN: 24-Band FFT Spectrum + Studio Scope / Lyrics / Album Art Wing
            Column {
                visible: root.hasRightColumn
                width: workspace.rightPaneWidth
                height: parent.height
                spacing: 0

                SpectrumDeck {
                    id: spectrumDeck
                    visible: root.showSpectrum
                    width: parent.width
                    height: workspace.specPaneHeight
                    engine: audioEngine
                }

                // Single dimmed horizontal hairline separating Spectrum and Visualizer Wing
                Text {
                    visible: root.bothRightVisible
                    width: parent.width
                    height: 1
                    color: Theme.border
                    dim: true
                    text: "─".repeat(Math.max(0, parent.width))
                }

                VisualizerDeck {
                    id: visualizerDeck
                    visible: root.showVisualizer
                    width: parent.width
                    height: workspace.visPaneHeight
                    engine: audioEngine
                    visMode: root.visMode
                    blendOverlaps: root.blendOverlaps
                    onCycleModeRequested: root.visMode = (root.visMode + 1) % root.visModeCount
                }
            }
        }

        Text {
            visible: !root.anyDeckVisible
            anchors.centerIn: parent
            text: "All decks hidden · 0 shade · 1 deck · 2 playlist · 3 spectrum · 4 wing · 5 eq"
            color: Theme.text
            dim: true
        }
    }

    // ==========================================
    // FOOTER KEYMAP BAR & MODAL DIALOGS
    // ==========================================
    KeyMapBar {
        id: footer
        visible: !root.shadeMode
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        engine: audioEngine
        showMainDeck: root.showMainDeck
        showPlaylist: root.showPlaylist
        showSpectrum: root.showSpectrum
        showVisualizer: root.showVisualizer
        showEq: root.showEq
        shadeMode: root.shadeMode
        blendOverlaps: root.blendOverlaps
        visMode: root.visMode
    }

    AddTrackDialog {
        id: addTrackDialog
        engine: audioEngine
        initialDir: root.lastBrowseDir
        onBrowseDirChanged: dirPath => {
            root.lastBrowseDir = dirPath;
        }
        onClosedAndRestoreFocus: root.forceActiveFocus()
    }

    JumpToFileDialog {
        id: jumpDialog
        engine: audioEngine
        onTrackActionFlashed: message => {
            mainDeck.flashAction(message);
        }
        onClosedAndRestoreFocus: root.forceActiveFocus()
    }

    HelpDialog {
        id: helpDialog
        onClosedAndRestoreFocus: root.forceActiveFocus()
    }
}
