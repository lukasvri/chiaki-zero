import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "."
import "../controls" as C

// Themed, gamepad-aware button (Up/Down move focus, Return/Cross clicks; see controls/Button.qml).
// kind: "primary" (accent fill) | "secondary" (fill + hairline) | "tertiary" (ghost: text only, accent)
//       | "danger" (red fill).
// glyph: optional GlyphHint action shown before the text (confirm | back | menu | alt | alt2 | l1 | r1
//        | l3 | r3): a controller glyph or, with keyboard/mouse in use, the keycap (glyphKey overrides it).
// icon.source: optional single-colour icon shown before the text (tinted with the text colour).
// Keyboard / controller focus shows the FocusRing outside the button (from controls/Button.qml).
C.Button {
    id: control
    property string kind: "primary"
    property string glyph: ""
    property string glyphKey: ""
    property bool large: false
    // Optional text colour (e.g. Theme.warning); fully transparent = the kind's own colour.
    property color textColor: "transparent"
    // Rotation of icon.source in degrees (animated), e.g. a chevron that turns when a section opens.
    property real iconRotation: 0

    readonly property bool filled: kind === "primary" || kind === "danger"
    readonly property color baseColor: {
        switch (kind) {
        case "primary": return Theme.accent;
        case "danger": return Theme.danger;
        case "secondary": return Theme.fill;
        default: return "transparent";
        }
    }
    readonly property color hoverColor: {
        switch (kind) {
        case "primary": return Theme.accentHover;
        case "danger": return Qt.lighter(Theme.danger, 1.08);
        case "secondary": return Theme.fillHover;
        default: return Theme.accentSubtle;
        }
    }
    readonly property color pressedColor: {
        switch (kind) {
        case "primary": return Theme.accentPressed;
        case "danger": return Qt.darker(Theme.danger, 1.12);
        case "secondary": return Theme.fillPressed;
        default: return Theme.accentSubtleHover;
        }
    }
    readonly property color foregroundColor: {
        if (!enabled)
            return Theme.textDisabled;
        if (textColor.a > 0)
            return textColor;
        if (filled)
            return Theme.onColor(baseColor);
        return kind === "tertiary" ? Theme.accent : Theme.text;
    }

    flat: true
    topInset: 0
    bottomInset: 0
    leftInset: 0
    rightInset: 0
    topPadding: large ? Theme.space3 : Theme.space2
    bottomPadding: large ? Theme.space3 : Theme.space2
    leftPadding: (glyphHint.visible || iconImage.visible) ? Theme.space3 : (kind === "tertiary" ? Theme.space3 : Theme.space5)
    rightPadding: kind === "tertiary" ? Theme.space3 : Theme.space5
    implicitWidth: Math.max(Theme.controlHeight, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(large ? Theme.controlHeightLarge : Theme.controlHeight,
                             implicitContentHeight + topPadding + bottomPadding)
    font.pixelSize: large ? Theme.fontLabel : Theme.fontBody
    font.weight: filled ? Theme.weightSemibold : Theme.weightMedium
    font.capitalization: Font.MixedCase
    Material.background: "transparent"
    Material.foreground: foregroundColor
    Material.roundedScale: Material.SmallScale
    hoverEnabled: true

    background: Rectangle {
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusS
        color: {
            if (!control.enabled)
                return control.kind === "tertiary" ? "transparent" : Theme.fill;
            if (control.down)
                return control.pressedColor;
            if (control.hovered)
                return control.hoverColor;
            return control.baseColor;
        }
        border.width: control.kind === "secondary" ? 1 : 0
        border.color: control.enabled && control.hovered ? Theme.strokeStrong : Theme.stroke
        opacity: control.enabled ? 1.0 : 0.6
        Behavior on color {
            enabled: control.visible
            ColorAnimation { duration: Theme.animFast }
        }
    }

    contentItem: Item {
        id: content
        readonly property real othersWidth: (glyphHint.visible ? glyphHint.implicitWidth + row.spacing : 0)
                                            + (iconImage.visible ? iconImage.width + row.spacing : 0)
        implicitWidth: othersWidth + (textLabel.visible ? textLabel.implicitWidth : 0)
        implicitHeight: Math.max(textLabel.implicitHeight, glyphHint.visible ? glyphHint.implicitHeight : 0,
                                 iconImage.visible ? iconImage.height : 0)

        Row {
            id: row
            anchors.centerIn: parent
            spacing: Theme.space2

            GlyphHint {
                id: glyphHint
                anchors.verticalCenter: parent.verticalCenter
                visible: control.glyph.length > 0 && available
                action: control.glyph
                keyText: control.glyphKey
                glyphSize: Math.round(control.font.pixelSize * 1.35)
            }
            Icon {
                id: iconImage
                anchors.verticalCenter: parent.verticalCenter
                visible: control.icon.source.toString() !== ""
                source: control.icon.source
                size: Math.round(control.font.pixelSize * 1.4)
                // Tinted like the text, so single-colour icons (black or white in the svg) both work.
                color: control.foregroundColor
                opacity: control.enabled ? 1.0 : 0.5
                rotation: control.iconRotation
                Behavior on rotation {
                    enabled: control.visible
                    NumberAnimation { duration: Theme.animMed; easing.type: Theme.easeOut }
                }
            }
            Label {
                id: textLabel
                anchors.verticalCenter: parent.verticalCenter
                visible: text.length > 0
                width: Math.max(0, Math.min(implicitWidth, content.width - content.othersWidth))
                text: control.text
                font: control.font
                color: control.foregroundColor
                elide: Text.ElideRight
            }
        }
    }
}
