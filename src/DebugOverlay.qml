pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// What is running right now, for when something looks or sounds wrong: the
// preset, its colors and where it came from, how hard the drawing is
// working, what is arriving from the music, and when the next change is. Off
// unless asked for (D, or the settings). It is small and half see-through, on
// a thin dark backing that keeps it readable over light without hiding the
// picture under it. Its width is fixed, whatever the window's, and numbers
// that change all the time keep theirs, so it moves only when what it lists
// does, and then only its last rows. Where the picture is narrower, its edge
// covers the rest.
Item {
    id: overlay
    // The Visualizer whose drawing is being reported.
    property var view
    // The Show's side of it, asked for a few times a second.
    property var stats: Show.stats()
    readonly property var details: view ? view.details : ({})

    readonly property int padX: 10
    readonly property int padY: 7
    width: grid.width + 2 * padX
    height: grid.implicitHeight + 2 * padY
    opacity: 0.85

    Rectangle {
        anchors.fill: parent
        radius: Math.min(4, Theme.radius)
        color: "#73000000"
    }

    Timer {
        interval: 250
        repeat: true
        running: overlay.visible
        triggeredOnStart: true
        onTriggered: overlay.stats = Show.stats()
    }

    readonly property int nameSize: 9
    readonly property int valueSize: 10
    // The values' column: the six bands on one line (30 letters of names, and
    // a bar, a number and the space after them for each).
    readonly property int valueWidth: Math.ceil(30 * letter) + 6 * (36 + meterNumber)
    readonly property real letter: letterMetrics.advanceWidth
    readonly property int meterNumber: Math.ceil(4 * letter) + 2
    readonly property int nameWidth: Math.ceil(nameMetrics.advanceWidth)
    readonly property color outline: "#70000000"

    function number(value, places) { return Number(value || 0).toFixed(places) }
    function thousands(value) { return Number(value || 0).toLocaleString(Qt.locale("en_US"), "f", 0) }
    // A long row wraps onto a second line, and only after a dot: the spaces,
    // dashes and slashes inside one part are kept from breaking, so
    // "zoom 1.012" or a driver version never splits in two.
    readonly property string separator: "\u00a0\u00a0·  "
    function glue(part) { return String(part).replace(/ /g, "\u00a0").replace(/([-\/])/g, "$1\u2060") }
    function join(parts) {
        return parts.filter(function (p) { return p && String(p).length > 0 }).map(glue).join(separator)
    }
    // A number in seven places, its sign's among them, so it keeps its room
    // as it changes: three decimals, fewer as it grows.
    function cell(value) {
        for (let places = 3; places >= 0; --places) {
            const text = number(value, places)
            if (text.length <= 7)
                return text.padStart(7)
        }
        return Number(value).toExponential(0).padStart(7)
    }
    // Names and values in columns, as many to a line as fit the width.
    function table(items) {
        const gap = 3
        const room = Math.floor((valueWidth - 1) / letter)
        const longest = items.reduce(function (most, item) { return Math.max(most, item.name.length) }, 0)
        const columns = Math.max(1, Math.floor((room + gap) / (longest + 1 + 7 + gap)))
        let text = ""
        items.forEach(function (item, i) {
            text += (i === 0 ? "" : i % columns === 0 ? "\n" : " ".repeat(gap)) + item.name.padEnd(longest + 1) + overlay.cell(item.value)
        })
        return text
    }

    readonly property string presetLine: join([
        Editor.name,
        Editor.shadowsBuiltin ? qsTr("your copy of a built-in") : Editor.yours ? qsTr("yours") : qsTr("built-in"),
        Editor.dirty ? qsTr("unsaved") : ""])
    readonly property string layerLine: stats.layerSummary && stats.layerSummary.length > 0 ? stats.layerSummary : qsTr("no layers")
    readonly property string problemLine: {
        const parts = []
        if (stats.errors > 0)
            parts.push(Ui.count(stats.errors, qsTr("1 error"), qsTr("%1 errors")))
        if (stats.warnings > 0)
            parts.push(Ui.count(stats.warnings, qsTr("1 warning"), qsTr("%1 warnings")))
        // The message is a sentence, so it may wrap between any words.
        const counts = join(parts)
        const message = Editor.problems.length > 0 ? Editor.problems[0].message : ""
        return counts.length > 0 && message.length > 0 ? counts + separator + message : counts + message
    }
    readonly property string nextLine: {
        const waiting = stats.waiting
        if (waiting === "never") return qsTr("never")
        if (waiting === "held") return qsTr("held")
        if (waiting === "hidden") return qsTr("waiting while hidden")
        if (waiting === "editing") return qsTr("waiting while the editor is open")
        if (waiting === "unsaved") return qsTr("waiting for unsaved changes")
        if (waiting === "alone") return qsTr("nothing to change to")
        const left = Math.ceil(stats.nextIn)
        return join([left > 0 ? qsTr("in %1 s").arg(left) : qsTr("on the next beat"),
                     Settings.shuffle ? qsTr("shuffle") : qsTr("in order"),
                     Catalog.keepToFilter && Catalog.filtering && Catalog.matchCount > 0 ? qsTr("among %1 filtered").arg(Catalog.matchCount) : "",
                     qsTr("%1 s blend, %2").arg(number(Settings.blendSeconds, 1)).arg(Settings.transition)])
    }
    readonly property string changeLine: join([
        view && view.blending ? qsTr("%1 %2 %").arg(details.changePattern || "").arg(Math.round(100 * (details.changeProgress || 0))) : "",
        // How many of the arriving preset's layers are made from the last one's.
        view && view.blending && details.layersArriving > 0
            ? qsTr("%1 of %2 paired").arg(details.layersPaired).arg(Ui.count(details.layersArriving, qsTr("1 layer"), qsTr("%1 layers"))) : "",
        details.building ? qsTr("building shaders") : ""])
    readonly property string drawingLine: view
        ? join([qsTr("%1 fps").arg(Math.round(view.fps)),
                qsTr("%1 ms a frame").arg(number(view.frameMs, 1)),
                qsTr("%1 ms worst").arg(number(view.worstMs, 1))])
        : ""
    readonly property string engineLine: join([
        qsTr("%1 ms in the engine").arg(number(details.engineMs, 2)),
        qsTr("%1 vertices").arg(thousands(details.vertices)),
        details.particles === 1 ? qsTr("1 particle") : qsTr("%1 particles").arg(thousands(details.particles))])
    readonly property string sizeLine: {
        if (!view)
            return ""
        const drawn = view.pictureWidth + "×" + view.pictureHeight
        const shown = view.pixelWidth + "×" + view.pixelHeight
        // On, but held back: in full screen on Windows, where it can't work.
        const glass = Settings.glass && !(Ui.window && Ui.window.glassHeld)
        return join([drawn === shown ? drawn : qsTr("%1 drawn, %2 shown").arg(drawn).arg(shown),
                     qsTr("quality %1 %").arg(Math.round(100 * Settings.quality)),
                     glass ? qsTr("glass %1 %").arg(Math.round(100 * Settings.glassOpacity)) : ""])
    }
    readonly property string graphicsLine: view
        ? join([view.graphics, details.glVersion,
                details.wide === undefined ? "" : details.wide ? qsTr("half-float picture") : qsTr("8-bit picture")])
        : ""
    // The costly passes this frame took, beside the two every frame has.
    readonly property string passLine: {
        const passes = details.passes
        return passes ? join([passes.ripples ? qsTr("ripples") : "", passes.softCopy ? qsTr("soft copy") : "",
                              passes.change ? qsTr("two presets") : "",
                              qsTr("bloom at %1 sizes").arg(passes.bloomLevels)]) : ""
    }
    function megabytes(bytes) { return qsTr("%1 MB").arg(thousands((bytes || 0) / 1048576)) }
    readonly property string memoryLine: join([
        stats.memory > 0 ? qsTr("%1 in use").arg(megabytes(stats.memory)) : "",
        qsTr("%1 of picture buffers").arg(megabytes(details.bufferBytes))])
    // The settings this preset drives, by formula or frame code, and the
    // variables of its own that frame code works out, as they come out this
    // frame. Pixel code may still bend the motion settings place by place.
    readonly property var live: details.live || ({})
    readonly property var driven: live.driven || []
    readonly property var own: live.own || []
    readonly property string clockLine: join([
        qsTr("%1 s").arg(number(live.time, 1)), qsTr("frame %1").arg(thousands(live.frame))])
    // What comes next, unless it's a mash-up, and how far the shuffle is.
    readonly property string upNextLine: {
        const next = stats.upNext
        if (!next || !next.name)
            return ""
        return join([next.mashup ? qsTr("%1, or a mash-up").arg(next.name) : next.name,
                     next.left === undefined ? "" : qsTr("%1 of %2 left").arg(next.left).arg(next.pool)])
    }
    // Where a mash-up's look and background came from; its name already
    // says where the motion and the layers did.
    readonly property string partsLine: {
        const parts = stats.parts || []
        if (parts.length !== 4)
            return ""
        return join([qsTr("look from %1").arg(parts[2]), qsTr("background from %1").arg(parts[3])])
    }
    readonly property string visitorLine: {
        const names = details.visitorNames || []
        return names.length > 0 ? names.join(", ") : Settings.visitors ? qsTr("none right now") : qsTr("off")
    }
    readonly property string soundLine: join([
        stats.source, number(stats.sampleRate / 1000, 0) + " kHz",
        Audio.error.length > 0 ? Audio.error : Audio.silent ? qsTr("silent") : qsTr("playing")])
    readonly property string tempoLine: join([
        stats.tempo > 0 ? qsTr("%1 BPM").arg(Math.round(stats.tempo)) : qsTr("no steady beat"),
        stats.beats === 1 ? qsTr("1 beat") : qsTr("%1 beats").arg(thousands(stats.beats)),
        qsTr("sensitivity ×%1").arg(number(stats.sensitivity, 2))])
    readonly property string trackLine: join([NowPlaying.title, NowPlaying.artist])
    readonly property string colorLine: join([
        Show.activePalette.length === 0 ? qsTr("each preset's own") : Show.activePalette,
        Settings.colorDrift ? qsTr("drifting") : ""])

    // The names' column is as wide as its longest name, there or not.
    TextMetrics {
        id: nameMetrics
        font.pixelSize: overlay.nameSize
        font.weight: Font.DemiBold
        font.letterSpacing: 0.6
        text: "VARIABLES"
    }
    // A property, unlike FontMetrics' advanceWidth(), which is asked once and
    // may be before the font is set.
    TextMetrics {
        id: letterMetrics
        font.family: Ui.mono
        font.pixelSize: overlay.valueSize
        text: "0"
    }
    component Name: Text {
        horizontalAlignment: Text.AlignRight
        Layout.preferredWidth: overlay.nameWidth
        font.pixelSize: overlay.nameSize
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 0.6
        color: Ui.textFaint
        style: Text.Outline
        styleColor: overlay.outline
        Layout.alignment: Qt.AlignBaseline | Qt.AlignRight
    }
    component Value: Text {
        font.family: Ui.mono
        font.pixelSize: overlay.valueSize
        color: Ui.text
        style: Text.Outline
        styleColor: overlay.outline
        wrapMode: Text.Wrap
        Layout.preferredWidth: overlay.valueWidth
        Layout.alignment: Qt.AlignBaseline
    }
    // One of the preset's lists of names and values.
    component Table: Value {
        property var items
        property string none
        property string note
        textFormat: Text.PlainText
        text: (items.length > 0 ? overlay.table(items) : none) + (note.length > 0 ? "\n" + note : "")
    }
    // A blank line between groups of rows.
    FontMetrics {
        id: lineMetrics
        font.family: Ui.mono
        font.pixelSize: overlay.valueSize
    }
    component Gap: Item { Layout.columnSpan: 2; implicitHeight: lineMetrics.height }
    // A name, a thin bar and the number, for one level as formulas know it.
    component Meter: Row {
        id: meter
        property string label
        property real value
        // Levels sit around 1 and peak near 2; the beat runs 0 to 1.
        property real full: 2
        property int barWidth: 26
        spacing: 4
        rightPadding: 10
        bottomPadding: 2
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: meter.label
            font.family: Ui.mono
            font.pixelSize: overlay.valueSize
            color: Ui.textDim
            style: Text.Outline
            styleColor: overlay.outline
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: meter.barWidth
            height: 2
            color: "#30ffffff"
            Rectangle {
                height: parent.height
                width: parent.width * Math.max(0, Math.min(1, meter.value / meter.full))
                color: meter.full === 1 ? Ui.text : Ui.textDim
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: overlay.meterNumber
            text: meter.value.toFixed(2)
            font.family: Ui.mono
            font.pixelSize: overlay.valueSize
            color: Ui.text
            style: Text.Outline
            styleColor: overlay.outline
        }
    }

    GridLayout {
        id: grid
        x: overlay.padX
        y: overlay.padY
        width: overlay.nameWidth + columnSpacing + overlay.valueWidth
        columns: 2
        columnSpacing: 10
        rowSpacing: 2

        // Above the last blank line every row is always there and one line
        // tall, so each stays in its place to be watched. A graphics card's
        // name may take two, but it never changes.
        Name { text: qsTr("Frame") }
        Value { text: overlay.drawingLine }
        Name { text: qsTr("Load") }
        Value { text: overlay.engineLine }
        Name { text: qsTr("Passes") }
        Value { text: overlay.passLine }
        Name { text: qsTr("Memory") }
        Value { text: overlay.memoryLine }
        Name { text: qsTr("Size") }
        Value { text: overlay.sizeLine }
        Name { text: qsTr("Graphics") }
        Value { text: overlay.graphicsLine }

        Gap {}
        Name { text: qsTr("Tempo") }
        Value { text: overlay.tempoLine }
        // By the names formulas use, so a number here can be typed there.
        Name { text: qsTr("Levels"); Layout.alignment: Qt.AlignTop | Qt.AlignRight }
        Row {
            Layout.alignment: Qt.AlignTop
            Repeater {
                model: ["bass", "mid", "treb", "vol", "beat"]
                Meter {
                    required property string modelData
                    label: modelData
                    value: overlay.stats[modelData] || 0
                    full: modelData === "beat" ? 1 : 2
                }
            }
        }
        // The six narrow ranges, lowest first, smoothed as their _att twins.
        Name { text: qsTr("Bands"); Layout.alignment: Qt.AlignTop | Qt.AlignRight }
        Row {
            Layout.alignment: Qt.AlignTop
            // A count for a model, so the meters are made once and only
            // their values follow each new reading: a fresh list would make
            // them anew four times a second, and add to the cost shown above.
            Repeater {
                model: overlay.stats.bands ? overlay.stats.bands.length : 0
                Meter {
                    required property int index
                    readonly property var band: overlay.stats.bands[index] || ({})
                    label: band.name || ""
                    value: band.level || 0
                    barWidth: 18
                }
            }
        }

        Gap {}
        Name { text: qsTr("Clock") }
        Value { text: overlay.clockLine }
        Name { text: qsTr("Colors") }
        Value { text: overlay.colorLine }
        Name { text: qsTr("Visitors") }
        Value { text: overlay.visitorLine }
        Name { text: qsTr("Next") }
        Value { text: overlay.nextLine }

        // Below it is all that comes and goes or grows, by what it lists or
        // by a long name. The change of preset, which comes and goes most,
        // is the last line of all.
        Gap {}
        Name { text: qsTr("Preset") }
        Value { text: overlay.presetLine }
        Name { text: qsTr("Layers") }
        Value { text: overlay.layerLine }
        Name { text: qsTr("Live") }
        Table {
            items: overlay.driven
            none: qsTr("nothing driven")
            note: overlay.live.pixelCode ? qsTr("pixel code bends the motion") : ""
        }
        Name { text: qsTr("Variables"); visible: overlay.own.length > 0 }
        Table { items: overlay.own; visible: overlay.own.length > 0 }
        Name { text: qsTr("Mash-up"); visible: overlay.partsLine.length > 0 }
        Value { text: overlay.partsLine; visible: overlay.partsLine.length > 0 }
        Name { text: qsTr("File"); visible: overlay.stats.path.length > 0 }
        // A path is cut in the middle rather than wrapped, which keeps the file's name.
        Value { text: overlay.stats.path; visible: overlay.stats.path.length > 0; wrapMode: Text.NoWrap; elide: Text.ElideMiddle }
        Name { text: qsTr("Problems"); visible: overlay.problemLine.length > 0; color: Ui.danger }
        Value { text: overlay.problemLine; visible: overlay.problemLine.length > 0; color: Ui.danger }
        Name { text: qsTr("Sound") }
        Value { text: overlay.soundLine }
        Name { text: qsTr("Track"); visible: overlay.trackLine.length > 0 }
        Value { text: overlay.trackLine; visible: overlay.trackLine.length > 0 }
        Name { text: qsTr("Up next"); visible: overlay.upNextLine.length > 0 }
        Value { text: overlay.upNextLine; visible: overlay.upNextLine.length > 0 }
        Name { text: qsTr("Changing"); visible: overlay.changeLine.length > 0 }
        Value { text: overlay.changeLine; visible: overlay.changeLine.length > 0; color: Ui.warning }
    }
}
