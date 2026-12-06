/** @param {Runner} app */
// Idle paint-hygiene scenario: pauses DemoSynth playback, waits for meters and
// peaks to finish decaying, and verifies zero dirtyDuringPaint and zero idle
// repaints while paused.
function main(app) {
    app.waitForText("QTAPE");
    app.sleep(250); // wall time: let C++ DemoSynth produce initial frames
    app.expectText("PLAYING");

    // Pause and allow VU meters, FFT peak caps, and oscilloscope fade to settle
    app.press("Space");
    app.expectText("PAUSED");
    app.sleep(2400); // wall time: peak gravity 0.02/tick settles in ~1.7 s

    const statsBefore = app.frameStats();
    const frameBefore = app.frameCount();
    app.sleep(400); // wall time: idle window must trigger zero repaints
    const statsAfter = app.frameStats();
    const frameAfter = app.frameCount();

    if (statsAfter.dirtyDuringPaintTotal !== 0)
        throw new Error("Expected dirtyDuringPaintTotal === 0, got " + statsAfter.dirtyDuringPaintTotal);
    if (frameAfter !== frameBefore)
        throw new Error("Idle repaints detected while paused: before=" + frameBefore + " after=" + frameAfter);
    if (statsBefore.frames <= 0)
        throw new Error("Expected at least one rendered frame before pause");
}
