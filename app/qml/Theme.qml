pragma Singleton
import QtQuick

// Design tokens. Dark is the default; light is optional (SRS 11.1).
QtObject {
    id: t
    property bool dark: true

    readonly property color bg: dark ? "#0d1016" : "#f3f5f9"
    readonly property color sidebar: dark ? "#0a0d12" : "#ffffff"
    readonly property color surface: dark ? "#151a23" : "#ffffff"
    readonly property color surfaceAlt: dark ? "#1b212c" : "#eef1f6"
    readonly property color hover: dark ? "#202837" : "#e6ebf3"
    readonly property color border: dark ? "#273041" : "#d8deea"
    readonly property color text: dark ? "#e9edf4" : "#151a26"
    readonly property color textDim: dark ? "#9ba7ba" : "#566176"
    readonly property color textFaint: dark ? "#6c788c" : "#8591a6"
    readonly property color accent: dark ? "#6a9bff" : "#2f6bed"
    readonly property color accentButton: dark ? "#3b6fe0" : "#2f6bed"
    readonly property color accentSoft: dark ? "#1b2a47" : "#e1ebff"
    readonly property color accentText: "#ffffff"
    readonly property color good: dark ? "#47c597" : "#188a63"
    readonly property color goodSoft: dark ? "#14302a" : "#dcf4ea"
    readonly property color warn: dark ? "#e6b34a" : "#a56a00"
    readonly property color warnSoft: dark ? "#38301a" : "#fdf0d2"
    readonly property color bad: dark ? "#f0716a" : "#c7352d"
    readonly property color badSoft: dark ? "#3a1f22" : "#fde3e1"

    readonly property int radius: 10
    readonly property int radiusSmall: 6
    readonly property int gap: 16
    readonly property string font: "Segoe UI"
    readonly property string mono: "Consolas"

    function toneColor(tone) {
        return tone === "good" ? good : tone === "warn" ? warn : tone === "bad" ? bad : tone === "accent" ? accent : textDim
    }
    function toneSoft(tone) {
        return tone === "good" ? goodSoft : tone === "warn" ? warnSoft : tone === "bad" ? badSoft : tone === "accent" ? accentSoft : surfaceAlt
    }
    // status vocabulary -> tone + glyph (colour is never the only signal)
    function completenessTone(c) { return c === "complete" ? "good" : c === "partial" ? "bad" : c === "uncertain" ? "warn" : "neutral" }
    function completenessGlyph(c) { return c === "complete" ? "✓" : c === "partial" ? "!" : c === "uncertain" ? "?" : "–" }
    function confidenceTone(c) { return c === "high" ? "good" : c === "medium" ? "warn" : c === "low" ? "bad" : "neutral" }
    function confidenceGlyph(c) { return c === "high" ? "●●●" : c === "medium" ? "●●○" : c === "low" ? "●○○" : "○○○" }
}
