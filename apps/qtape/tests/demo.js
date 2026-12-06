/** @param {Runner} app */
function main(app) {
    app.waitForText("QTAPE");
    app.marker("QTAPE Deck, Waveform Scrub & Studio Metering");
    // Wall time: C++ DemoSynth PCM timer drives real-time FFT, LUFS & Braille scope
    app.sleep(700);
    app.expectText("DEMO");
    app.expectText("[CLASSIC]");
    app.expectText("SYNTHWAVE RUNNER");
    app.expectText("SPECTRUM // 24-BAND FFT");
    app.expectText("LUFS");
    app.expectText("VISUALIZER // STEREO SCOPE");

    // 10-Band EQ Deck (5) + Live Preset Cycling (Y)
    app.marker("10-Band PCM Equalizer");
    app.typeText("5");
    app.expectText("[FLAT]");
    app.sleep(400);
    app.typeText("y");
    app.expectText("[ROCK]");
    app.sleep(450);
    app.typeText("y");
    app.expectText("[ELECTRONIC]");
    app.sleep(500);
    app.typeText("5");

    // Jump-to-File fuzzy search (J)
    app.marker("Jump to File");
    app.typeText("j");
    app.expectText("JUMP TO FILE");
    app.sleep(250);
    app.typeText("acid");
    app.sleep(350);
    app.press("Return");
    app.expectText("ACID OVERDRIVE");
    app.sleep(500);

    // Return to Track 1 so Lyrics & Cassette Art shine
    app.clickText("1. Neon Pulse");
    app.expectText("SYNTHWAVE RUNNER");

    // ANSI Skin Cycling (K) -> showcase TAPE DECK skin
    app.marker("ANSI Skins");
    app.typeText("k");
    app.expectText("[AMBER AMP]");
    app.sleep(400);
    app.typeText("k");
    app.expectText("[CYBER NEON]");
    app.sleep(400);
    app.typeText("k");
    app.expectText("[TAPE DECK]");
    app.sleep(600);

    // Visualizer & Studio Wing Modes (W)
    app.marker("Phosphor CRT Scope");
    app.typeText("w");
    app.expectText("VISUALIZER // PHOSPHOR SCOPE");
    app.sleep(650);

    app.marker("Radial Scope");
    app.typeText("w");
    app.expectText("VISUALIZER // RADIAL SCOPE");
    app.sleep(650);

    app.marker("XY Goniometer");
    app.typeText("w");
    app.expectText("VISUALIZER // XY GONIOMETER");
    app.sleep(700);

    app.marker("Spectrogram Waterfall");
    app.typeText("w");
    app.expectText("VISUALIZER // SPECTROGRAM");
    app.sleep(800);

    app.marker("Synced Lyrics");
    app.typeText("w");
    app.expectText("INSPECTOR // SYNCED LYRICS");
    app.sleep(750);

    app.marker("Album Art & Track Info");
    app.typeText("w");
    app.expectText("INSPECTOR // ALBUM ART & INFO");
    app.sleep(850);

    app.typeText("w");
    app.expectText("VISUALIZER // STEREO SCOPE");

    // Shade Mode (0) for tmux / zellij splits
    app.marker("3-Row Shade Mode");
    app.typeText("0");
    app.expectText("[0 Full]");
    app.sleep(800);
    app.typeText("0");
    app.expectText("SPECTRUM // 24-BAND FFT");
    app.sleep(400);

    app.stopRecording();
}
