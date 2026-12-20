import QtQuick

// The app's dark background gradient, pre-rendered with dither. bgTop -> bgBottom spans only 9-17 codes per
// channel, so the plain 8-bit Gradient shows every code as a visible horizontal band on a full-range display.
// Noise added after the gradient is drawn cannot fix that (the steps are already in the framebuffer), so the
// dither is baked into these 32 x 1440 images (tools: random +-0.5 code before rounding, same colour stops).
// Place it as the last child of the gradient Rectangle it replaces; midStop 0.55 / 0.6 = the variants with a
// blue top (OnboardingView, ConnectOverlay). Never use it over the stream picture.
Image {
    property real midStop: 0
    anchors.fill: parent
    source: midStop > 0.58 ? "qrc:/ui/bg_dither_060.png"
          : midStop > 0 ? "qrc:/ui/bg_dither_055.png" : "qrc:/ui/bg_dither.png"
    fillMode: Image.TileHorizontally
    smooth: false
    cache: true
}
