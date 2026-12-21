.pragma library

// What the stream view shows while nothing comes from the console. Import with:
//   import "stream/ConnectionState.js" as ConnectionState
// Tests: test/qml/tst_streamview.qml.

// "" all is well, "silent" a notice over the running picture, "lost" an overlay that takes the input.
// Shorter outages often end by themselves, so the notice does not take the input from the game.
function stage(secondsWithoutData) {
    if (secondsWithoutData >= 8)
        return "lost";
    return secondsWithoutData >= 3 ? "silent" : "";
}
