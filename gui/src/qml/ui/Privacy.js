.pragma library

// What streamer mode hides, in one place. Import with: import "ui/Privacy.js" as Privacy
// Console names that fall back to an address are masked in C++ (playertext.h).
// Tests: test/qml/privacy.test.mjs (node).

// The PSN online ID as the player may see it: empty when unknown or hidden
function onlineId(id, streamer) {
    return streamer || !id ? "" : id;
}
