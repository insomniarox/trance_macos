pragma Singleton
import QtQuick

// The look every panel shares: one set of surfaces, text strengths and
// sizes, so the browser, the editor, the settings and the overlays read as
// one app. The accent and the corner radius are not here; those follow the
// desktop and come from Theme.
//
// The accent means what is on, chosen, or changed by you. The preset
// showing, a chosen chip, tab or menu entry, a switch that is on, a star,
// skip or list a preset is in, the field the keys go to, selected text, and
// the marks of changes waiting to be saved. One exception, the owner's
// choice: the level meter's ranges. Nothing else takes it: not what is the
// user's own, problems, other amounts, or the app's own mark, which is brand
// below. The test accentMeansOnChosenOrChanged counts every use.
QtObject {
    // The window the panels are in, for its help tips and dialogs (showHelp,
    // askName, confirm and the like). Main.qml sets it once it is up.
    property Main window: null

    // Panels sit over the picture, so they are dark whatever the theme.
    readonly property color panel: "#f40f0f13"
    readonly property color popup: "#ff1a1a20"
    readonly property color scrim: "#c8000000"
    readonly property color card: "#0cffffff"
    readonly property color field: "#16ffffff"
    readonly property color fieldHover: "#1fffffff"
    readonly property color fieldActive: "#2cffffff"
    readonly property color hover: "#14ffffff"
    readonly property color line: "#1cffffff"

    readonly property color text: "#f0ffffff"
    readonly property color textDim: "#a8ffffff"
    readonly property color textFaint: "#70ffffff"
    readonly property color danger: "#ff8a8a"
    // Behind the word on a button that can't be undone; the text stays white.
    readonly property color dangerFill: "#c62f2f"
    readonly property color warning: "#e0c070"
    // Trance's own yellow, for its mark: the start logo and the About icon.
    readonly property color brand: "#ffd60a"

    readonly property int title: 15
    readonly property int body: 13
    readonly property int small: 12
    readonly property int tiny: 11

    readonly property int control: 30   // the height of a field, list or button
    readonly property int row: 44       // the least height of a line of settings
    readonly property int pad: 16       // from a panel's edge to what is in it
    // Qt's name for macOS.
    readonly property bool mac: Qt.platform.os === "osx"
    // Windows and macOS have no font that answers to "monospace".
    readonly property string mono: Qt.platform.os === "windows" ? "Consolas" : mac ? "Menlo" : "monospace"

    // "1 layer", "3 layers": many has a %1 for the count.
    function count(n, one, many) { return n === 1 ? one : many.arg(n) }
}
