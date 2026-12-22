.pragma library

// What the stream view shows while nothing comes from the console. Import with:
//   import "stream/ConnectionState.js" as ConnectionState
// Tests: test/qml/tst_streamview.qml.

// "" all is well, "silent" a notice over the running picture, "lost" an overlay that takes the input,
// "reconnecting" the same overlay once the session has given up the old connection and makes a new one.
// Shorter outages often end by themselves, so the notice does not take the input from the game.
function stage(secondsWithoutData, reconnecting) {
    if (reconnecting)
        return "reconnecting";
    if (secondsWithoutData >= 8)
        return "lost";
    return secondsWithoutData >= 3 ? "silent" : "";
}
