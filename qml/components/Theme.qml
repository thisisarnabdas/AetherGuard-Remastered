pragma Singleton

import QtQuick

// Central design tokens (evolved from the original app's CSS palette:
// hue-250 violet primary on deep blue-charcoal surfaces).
QtObject {
    id: theme

    property bool animations: true

    // Surfaces
    readonly property color bg: "#0d0d17"
    readonly property color bgTop: "#17172a"
    readonly property color surface: "#1b1b2d"
    readonly property color surface2: "#232338"
    readonly property color surfaceHover: "#2c2c47"
    readonly property color surfacePressed: "#343453"
    readonly property color border: "#2e2e4a"
    readonly property color borderSoft: "#262640"

    // Brand
    readonly property color primary: "#6c63ff"
    readonly property color primaryLight: "#8b7cff"
    readonly property color primaryDark: "#4a3fd6"
    readonly property color accent: "#22d3ee"
    readonly property color accent2: "#a78bfa"

    // Semantic
    readonly property color success: "#34d399"
    readonly property color danger: "#fb7185"
    readonly property color dangerDark: "#e11d48"
    readonly property color warning: "#fbbf24"

    // Text
    readonly property color text: "#f4f3fb"
    readonly property color textSub: "#a7a5c0"
    readonly property color textDim: "#6f6d8a"

    // Shape & type
    readonly property int radius: 14
    readonly property int radiusSm: 10
    readonly property int radiusXs: 8
    readonly property int spacing: 16
    readonly property string fontFamily: Qt.application.font.family

    // Touch platforms (Android/iOS) get larger hit targets.
    readonly property bool isTouchPlatform:
        Qt.platform.os === "android" || Qt.platform.os === "ios"
    readonly property int touchHeight: isTouchPlatform ? 48 : 42
    readonly property int touchHeightCompact: isTouchPlatform ? 40 : 32

    function dur(ms) { return animations ? ms : 0; }

    readonly property var avatarColors: [
        "#6c63ff", "#22d3ee", "#34d399", "#f59e0b",
        "#ec4899", "#8b5cf6", "#06b6d4", "#84cc16"
    ]
    function avatarColorFor(seed) {
        let h = 0;
        const s = String(seed || "?");
        for (let i = 0; i < s.length; ++i)
            h = ((h << 5) - h + s.charCodeAt(i)) | 0;
        const idx = Math.abs(h) % avatarColors.length;
        return avatarColors[idx];
    }
}
