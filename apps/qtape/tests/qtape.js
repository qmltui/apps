/** @param {Runner} terminal */
// qtape Milestone 1 smoke scenario (120x36).
// Verifies the rebranded QTAPE 8-row deck, 4 ANSI skins (including TAPE DECK),
// 3-row Shade Mode (0), Jump-to-File search (J), interactive File Browser (L),
// Help overlay (?), Mute (M), 3-state Repeat (R), Queue (E), Speed ('),
// deck toggles (1-4), and oscilloscope mode cycling (W).
function main(terminal) {
    terminal.waitForText("QTAPE");
    terminal.sleep(300); // wall time: C++ synth timer builds up levels
    terminal.expectText("DEMO");
    terminal.expectText("[CLASSIC]");
    terminal.expectText("PLAYLIST");
    terminal.expectText("1. Neon Pulse - Synthwave Runner");
    terminal.expectText("2. SubGrid - Acid Overdrive");
    terminal.expectText("SPECTRUM // 24-BAND FFT");
    terminal.expectText("VISUALIZER // STEREO SCOPE");
    terminal.expectText("PLAYING");
    terminal.expectText("├");
    terminal.expectText("Quit");
    terminal.captureText("qtape/initial.txt");

    // Winamp Action Marquee: Volume, Mute, Balance, Speed, Skin cycling (4 skins), Llama Easter egg
    terminal.typeText("+");
    terminal.expectText("VOLUME: 85%");
    terminal.typeText("-");
    terminal.expectText("VOLUME: 80%");
    terminal.typeText("m");
    terminal.expectText("MUTED");
    terminal.typeText("m");
    terminal.expectNoText("MUTED");

    terminal.typeText(".");
    terminal.expectText("BALANCE: 10% RIGHT");
    terminal.typeText(",");
    terminal.expectText("BALANCE: CENTER");

    terminal.typeText("'");
    terminal.expectText("SPEED: 1.10x");
    terminal.typeText("\\");
    terminal.expectText("SPEED: 1.00x");

    terminal.typeText("k");
    terminal.expectText("[AMBER AMP]");
    terminal.typeText("k");
    terminal.expectText("[CYBER NEON]");
    terminal.typeText("k");
    terminal.expectText("[TAPE DECK]");
    terminal.typeText("k");
    terminal.expectText("[CLASSIC]");

    terminal.clickText("⚡ QTAPE");
    terminal.expectText("WHIPS THE LLAMA'S ASS!");

    // 3-state Repeat cycling: ALL -> ONE -> OFF -> ALL
    terminal.typeText("r");
    terminal.expectText("REPEAT: ONE");
    terminal.expectText("REP1");
    terminal.typeText("r");
    terminal.expectText("REPEAT: OFF");
    terminal.typeText("r");
    terminal.expectText("REPEAT: ALL");

    // Clicking LCD mini-visualizer cycles to Braille Oscilloscope inside the recessed LCD
    terminal.click(8, 3);
    terminal.expectText("LCD ANALYZER: OSCILLOSCOPE");
    terminal.captureText("qtape/lcd_scope.txt");
    terminal.click(8, 3);
    terminal.expectText("LCD ANALYZER: OFF");
    terminal.click(8, 3);
    terminal.expectText("LCD ANALYZER: SPECTRUM");

    // Shade Mode (0): collapses to 3-row tmux strip and restores cleanly
    terminal.typeText("0");
    terminal.expectText("[0 Full]");
    terminal.expectNoText("SPECTRUM // 24-BAND FFT");
    terminal.captureText("qtape/shade_mode.txt");
    terminal.typeText("0");
    terminal.expectText("SPECTRUM // 24-BAND FFT");

    // Jump-to-File modal (J): filter to Phosphor Horizon and play via Enter
    terminal.typeText("j");
    terminal.expectText("JUMP TO FILE");
    terminal.typeText("phosphor");
    terminal.expectText("Demoscene - Phosphor Horizon");
    terminal.captureText("qtape/jump_dialog.txt");
    terminal.press("Return");
    terminal.expectNoText("JUMP TO FILE");
    terminal.expectText("PHOSPHOR HORIZON");

    // Help overlay (?): opens and closes on Escape without quitting
    terminal.typeText("?");
    terminal.expectText("KEYBOARD & MOUSE SHORTCUTS");
    terminal.captureText("qtape/help_dialog.txt");
    terminal.press("Escape");
    terminal.expectNoText("KEYBOARD & MOUSE SHORTCUTS");

    // 1-4 deck toggles and hide-all restore
    terminal.typeText("1");
    terminal.expectNoText("⚡ QTAPE");
    terminal.expectText("PLAYLIST");
    terminal.typeText("1");
    terminal.expectText("⚡ QTAPE");

    terminal.typeText("3");
    terminal.typeText("4");
    terminal.expectNoText("SPECTRUM // 24-BAND FFT");
    terminal.expectNoText("VISUALIZER //");
    terminal.typeText("3");
    terminal.typeText("4");
    terminal.expectText("SPECTRUM // 24-BAND FFT");

    // Playlist Play-Next queue badge [Q1]
    terminal.clickText("1. Neon Pulse");
    terminal.expectText("SYNTHWAVE RUNNER");
    terminal.press("Down");
    terminal.typeText("e");
    terminal.expectText("[Q1]");
    terminal.typeText("e"); // toggle off
    terminal.expectNoText("[Q1]");

    // Transport: Space pauses, V stops, X plays
    terminal.press("Space");
    terminal.expectText("PAUSED");
    terminal.typeText("v");
    terminal.expectText("STOPPED");
    terminal.typeText("x");
    terminal.expectText("PLAYING");

    // Load / Browse Media modal (L opens, clicking <UP> navigates safely without delegate crash, Escape closes)
    terminal.typeText("l");
    terminal.expectText("LOAD / BROWSE MEDIA");
    terminal.expectText("DIR ");
    terminal.captureText("qtape/load_dialog.txt");
    terminal.clickText("<UP>");
    terminal.expectText("LOAD / BROWSE MEDIA");
    terminal.press("Escape");
    terminal.expectNoText("LOAD / BROWSE MEDIA");
    terminal.expectText("PLAYLIST");

    // W cycles wing modes: Stereo -> Phosphor -> Radial -> XY -> Spectrogram -> Lyrics -> Album Art -> Stereo
    terminal.typeText("w");
    terminal.sleep(200); // wall time: C++ synth timer fills the phosphor scope
    terminal.expectText("VISUALIZER // PHOSPHOR SCOPE");
    terminal.expectRegex("[⠁-⣿]");
    terminal.captureText("qtape/phosphor_scope.txt");

    terminal.typeText("w");
    terminal.sleep(200); // wall time: C++ synth timer fills the radial scope
    terminal.expectText("VISUALIZER // RADIAL SCOPE");
    terminal.expectRegex("[⠁-⣿]");
    terminal.captureText("qtape/radial_scope.txt");

    terminal.typeText("w");
    terminal.sleep(200); // wall time: C++ synth timer feeds XY goniometer
    terminal.expectText("VISUALIZER // XY GONIOMETER");
    terminal.expectRegex("[⠁-⣿]");
    terminal.captureText("qtape/xy_goniometer.txt");

    terminal.typeText("w");
    terminal.sleep(200); // wall time: C++ synth timer feeds spectrogram waterfall
    terminal.expectText("VISUALIZER // SPECTROGRAM");
    terminal.expectRegex("[⠁-⣿]");
    terminal.captureText("qtape/spectrogram.txt");

    terminal.typeText("w");
    terminal.expectText("INSPECTOR // SYNCED LYRICS");
    terminal.expectText("demo_synth.lrc");
    terminal.captureText("qtape/lyrics.txt");

    terminal.typeText("w");
    terminal.expectText("INSPECTOR // ALBUM ART & INFO");
    terminal.expectText("FORMAT");
    terminal.captureText("qtape/album_art.txt");

    terminal.typeText("w");
    terminal.expectText("VISUALIZER // STEREO SCOPE");

    // 10-Band EQ Deck (5) and EQ preset cycling (Y)
    terminal.typeText("5");
    terminal.expectText("[FLAT]");
    terminal.expectText("PRE");
    terminal.expectText("16k");
    terminal.typeText("y");
    terminal.expectText("[ROCK]");
    terminal.captureText("qtape/eq_deck.txt");
    terminal.typeText("5");
    terminal.expectNoText("PRE");

    // Studio telemetry strip (LUFS & Phase Correlation), Scope Freeze (F), Mid/Side (G), A-B Loop (I/O/U)
    terminal.expectText("LUFS");
    terminal.expectText("φ -1");

    terminal.typeText("f");
    terminal.expectText("HOLD");
    terminal.typeText("f");
    terminal.expectNoText("HOLD");

    terminal.typeText("g");
    terminal.expectText("MID/SIDE SCOPE");
    terminal.typeText("g");
    terminal.expectText("STEREO SCOPE");

    terminal.typeText("i");
    terminal.expectText("[A..]");
    terminal.press("Right");
    terminal.typeText("o");
    terminal.expectText("[A⇄B]");
    terminal.typeText("u");
    terminal.expectNoText("[A⇄B]");

    terminal.captureText("qtape/final.txt");
}
