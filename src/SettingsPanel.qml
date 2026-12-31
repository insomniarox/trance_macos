import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The app's own settings: what it listens to, how presets come and go, and
// what is shown over the picture. They hold whatever preset is showing, and
// nothing here is saved into a preset. A preset's own settings are in the
// editor.
SidePanel {
    id: panel
    title: qsTr("Settings")
    scope: qsTr("For every preset")
    signal aboutRequested()
    tools: IconButton { glyph: "info"; tip: qsTr("About Trance"); onClicked: panel.aboutRequested() }

    // One setting: what it is on the left, the control for it on the right.
    component Setting: Item {
        id: setting
        property string label
        property string note
        // The note is something wrong, rather than what the setting does.
        property bool alert: false
        default property alias control: slot.data
        readonly property bool first: parent !== null && parent.children[0] === setting
        Layout.fillWidth: true
        implicitHeight: Math.max(Ui.row, words.implicitHeight + 22)
        Rectangle {
            visible: !setting.first
            anchors { left: parent.left; right: parent.right; leftMargin: 12; rightMargin: 12 }
            height: 1
            color: Ui.line
        }
        RowLayout {
            anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
            spacing: 14
            // In a narrow window the words keep room for a short word and the
            // controls give way, down to their least, rather than run over
            // the words and past the panel's edge. At the window's least
            // width, 640, a row has 264 px: Change preset, with its seconds,
            // fits with these.
            ColumnLayout {
                id: words
                Layout.fillWidth: true
                Layout.minimumWidth: 64
                spacing: 2
                Label {
                    Layout.fillWidth: true
                    text: setting.label
                    font.pixelSize: Ui.body
                    color: Ui.text
                    wrapMode: Text.WordWrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: setting.note
                    font.pixelSize: Ui.tiny
                    color: setting.alert ? Ui.danger : Ui.textFaint
                    wrapMode: Text.WordWrap
                }
            }
            RowLayout {
                id: slot
                spacing: 10
                Layout.alignment: Qt.AlignVCenter
                Layout.fillWidth: true
                Layout.maximumWidth: implicitWidth
            }
        }
    }
    // Settings that belong together, under one heading.
    component Group: ColumnLayout {
        id: group
        property string heading
        default property alias settings: rows.data
        Layout.fillWidth: true
        spacing: 6
        Label {
            Layout.leftMargin: 2
            text: group.heading
            font.pixelSize: Ui.tiny
            font.weight: Font.DemiBold
            font.capitalization: Font.AllUppercase
            font.letterSpacing: 0.8
            color: Ui.textDim
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: rows.implicitHeight
            radius: Math.min(4, Theme.radius)
            color: Ui.card
            ColumnLayout { id: rows; anchors.fill: parent; spacing: 0 }
        }
    }
    // A picker or slider at its usual width while there is room, narrower
    // when there isn't.
    component Choice: Picker {
        Layout.fillWidth: true
        Layout.minimumWidth: 96
        Layout.maximumWidth: implicitWidth
    }
    component Slider: ValueSlider {
        Layout.fillWidth: true
        Layout.minimumWidth: 70
        Layout.maximumWidth: Layout.preferredWidth
    }
    component Amount: Label {
        Layout.preferredWidth: 44
        horizontalAlignment: Text.AlignRight
        font.pixelSize: Ui.small
        color: Ui.textDim
    }

    // The list of things to listen to keeps up with applications starting
    // and stopping their sound for as long as it is on screen.
    Timer {
        interval: 3000
        repeat: true
        triggeredOnStart: true
        // Not while its list is open: a row could move under the pointer.
        running: panel.visible && !sourcePicker.popup.visible
        onTriggered: Audio.refreshSources()
    }

    Flickable {
        anchors.fill: parent
        clip: true
        contentHeight: column.implicitHeight + 2 * Ui.pad
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: column
            x: Ui.pad
            y: Ui.pad
            width: parent.width - 2 * Ui.pad
            spacing: 20

            Group {
                heading: qsTr("Sound")
                Setting {
                    label: qsTr("Listen to")
                    alert: Audio.error.length > 0
                    note: Audio.error.length > 0 ? Audio.error
                        : Settings.source === "demo" ? qsTr("A short trance loop played through your speakers, to try the presets with. Next time Trance starts on everything that's playing.")
                        : qsTr("Pick one application to follow only its sound. It keeps playing through your speakers as before.")
                    Choice {
                        id: sourcePicker
                        // Everything, each application making sound, then
                        // the outputs and inputs there is a choice between.
                        model: Audio.sources
                        textRole: "label"
                        sectionRole: "section"
                        // Case aside, as capture goes: `trance source firefox`
                        // follows the Firefox that is listed.
                        function place() {
                            const wanted = Settings.source.toLowerCase()
                            for (let i = 0; i < Audio.sources.length; ++i)
                                if (Audio.sources[i].id.toLowerCase() === wanted)
                                    return i
                            return 0
                        }
                        currentIndex: place()
                        // Placed again on a new list, and still following
                        // the source after: a plain assignment would end
                        // the binding, so M or `trance source` went unseen.
                        onModelChanged: currentIndex = Qt.binding(place)
                        onActivated: Settings.source = Audio.sources[currentIndex].id
                        onPressedChanged: if (pressed) Audio.refreshSources()
                    }
                }
                Setting {
                    label: qsTr("Sensitivity")
                    note: qsTr("How hard the picture reacts.")
                    LevelMeter { barHeight: 22 }
                    Slider {
                        Layout.preferredWidth: 115
                        from: 0.2; to: 4
                        value: Settings.sensitivity
                        onMoved: Settings.sensitivity = value
                    }
                    Amount { text: Math.round(Settings.sensitivity * 100) + "%" }
                }
            }

            Group {
                heading: qsTr("Presets")
                Setting {
                    label: qsTr("Change preset")
                    RowLayout {
                        spacing: 8
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth
                        // A time of one's own, in seconds: shown for Custom,
                        // and for any time saved that isn't one of the steps.
                        CompactField {
                            id: customSeconds
                            visible: changeEvery.custom
                            implicitWidth: 64
                            placeholder: qsTr("seconds")
                            readonly property int current: Settings.cycleSeconds
                            onCurrentChanged: if (!editing) text = current
                            Component.onCompleted: text = current
                            onCommitted: function (typed) {
                                const seconds = parseInt(typed)
                                if (seconds >= 1 && seconds <= 3600)
                                    Settings.cycleSeconds = seconds
                                customSeconds.text = Settings.cycleSeconds
                            }
                            onCancelled: text = current
                            // Enter applies the time and lets the box go, so
                            // it is seen to have taken.
                            onAccepted: leave()
                        }
                        Label {
                            visible: changeEvery.custom
                            text: qsTr("s")
                            font.pixelSize: Ui.body
                            color: Ui.textDim
                        }
                        Choice {
                            id: changeEvery
                            readonly property var steps: [0, 10, 15, 30, 60, 120, 300]
                            // Custom was picked, or what is saved isn't a step.
                            property bool choosing: false
                            readonly property bool custom: choosing || steps.indexOf(Settings.cycleSeconds) < 0
                            model: steps.map(function (s) {
                                return s === 0 ? qsTr("Never") : s < 60 ? qsTr("Every %1 s").arg(s) : qsTr("Every %1 min").arg(s / 60)
                            }).concat([qsTr("Custom")])
                            currentIndex: custom ? steps.length : steps.indexOf(Settings.cycleSeconds)
                            onActivated: {
                                choosing = currentIndex === steps.length
                                if (choosing)
                                    customSeconds.take()
                                else
                                    Settings.cycleSeconds = steps[currentIndex]
                            }
                        }
                    }
                }
                Setting {
                    label: qsTr("Shuffle")
                    note: qsTr("Every preset is shown once before any comes round again.")
                    Toggle { checked: Settings.shuffle; onToggled: Settings.shuffle = checked }
                }
                Setting {
                    label: qsTr("Hold this preset")
                    Toggle { checked: Settings.locked; onToggled: Settings.locked = checked }
                }
                Setting {
                    label: qsTr("Transition")
                    Choice {
                        // Labelled by the schema's names, so a style added or
                        // moved in C++ can't take another's label.
                        readonly property var labels: ({
                            mixed: qsTr("Mixed"), dissolve: qsTr("Dissolve"), center: qsTr("From the middle"),
                            edges: qsTr("From the edges"), sweep: qsTr("Sweep"), clouds: qsTr("Clouds"),
                            wipe: qsTr("Wipe"), blinds: qsTr("Blinds"), tiles: qsTr("Tiles"),
                            spiral: qsTr("Spiral"), shards: qsTr("Shards"), ink: qsTr("Ink"),
                            light: qsTr("Light"), melt: qsTr("Melt"), ripples: qsTr("Ripples"),
                            gather: qsTr("Gather")
                        })
                        model: Editor.schema.transitions.map(name => labels[name] || name)
                        currentIndex: Math.max(0, Editor.schema.transitions.indexOf(Settings.transition))
                        onActivated: Settings.transition = Editor.schema.transitions[currentIndex]
                    }
                }
                Setting {
                    label: qsTr("Blend time")
                    note: qsTr("Manual skipping is 1.2 s at most.")
                    Slider {
                        Layout.preferredWidth: 154
                        from: 0; to: 12
                        value: Settings.blendSeconds
                        onMoved: Settings.blendSeconds = Math.round(value * 10) / 10
                    }
                    Amount { text: Settings.blendSeconds.toFixed(1) + " s" }
                }
                Setting {
                    label: qsTr("Mash-ups")
                    note: qsTr("Now and then, a preset put together from parts of others: one's motion, another's layers, a third's colors.")
                    Toggle { checked: Settings.mashups; onToggled: Settings.mashups = checked }
                }
                Setting {
                    label: qsTr("Visitors")
                    note: qsTr("Small extras that drop in over any preset for a while and leave again.")
                    Toggle { checked: Settings.visitors; onToggled: Settings.visitors = checked }
                }
            }

            Group {
                heading: qsTr("Picture")
                Setting {
                    label: qsTr("Colors")
                    note: qsTr("One palette for every preset, in place of its own. The editor shows the preset's own.")
                    Choice {
                        model: [qsTr("Each preset's own")].concat(Editor.schema.palettes)
                        currentIndex: Editor.schema.palettes.indexOf(Settings.paletteOverride) + 1
                        onActivated: Settings.paletteOverride = currentIndex === 0 ? "" : Editor.schema.palettes[currentIndex - 1]
                    }
                }
                Setting {
                    label: qsTr("Colors drift")
                    note: qsTr("The palette changes by itself every half minute or so.")
                    Toggle { checked: Settings.colorDrift; onToggled: Settings.colorDrift = checked }
                }
                Setting {
                    label: qsTr("Glass")
                    // Turned on in full screen on Windows it does nothing,
                    // as G says; the switch says so too.
                    note: Ui.window && Ui.window.glassHeld ? Ui.window.glassHeldText
                        : qsTr("Black turns see-through, so the desktop shows behind the picture.")
                    alert: Ui.window !== null && Ui.window.glassHeld
                    Toggle { checked: Settings.glass; onToggled: Settings.glass = checked }
                }
                Setting {
                    label: qsTr("Glass opacity")
                    note: qsTr("How dark the glass is, from clear to solid black.")
                    opacity: Settings.glass ? 1 : 0.4
                    Slider {
                        Layout.preferredWidth: 154
                        enabled: Settings.glass
                        from: 0; to: 1
                        value: Settings.glassOpacity
                        onMoved: Settings.glassOpacity = Math.round(value * 100) / 100
                    }
                    Amount { text: Math.round(Settings.glassOpacity * 100) + "%" }
                }
                Setting {
                    label: qsTr("Detail")
                    note: qsTr("Lower detail is lighter on the graphics card.")
                    Choice {
                        readonly property var steps: [1, 0.75, 0.5]
                        model: ["100%", "75%", "50%"]
                        currentIndex: Settings.quality > 0.9 ? 0 : Settings.quality > 0.6 ? 1 : 2
                        onActivated: Settings.quality = steps[currentIndex]
                    }
                }
                Setting {
                    label: qsTr("Picture size")
                    note: qsTr("4K is sharper on a 4K screen but over twice the work; built-in graphics may stutter as presets blend.")
                    Choice {
                        readonly property var steps: [1440, 2160]
                        model: [qsTr("Up to 1440p"), qsTr("Up to 4K")]
                        currentIndex: Settings.maxLines >= 2160 ? 1 : 0
                        onActivated: Settings.maxLines = steps[currentIndex]
                    }
                }
            }

            Group {
                heading: qsTr("On screen")
                Setting {
                    label: qsTr("Preset names")
                    note: qsTr("Show a preset's name when it comes on.")
                    Toggle { checked: Settings.showNames; onToggled: Settings.showNames = checked }
                }
                Setting {
                    visible: !Ui.mac
                    label: qsTr("Track titles")
                    Choice {
                        readonly property var styles: ["corner", "picture", "off"]
                        model: [qsTr("In the corner"), qsTr("In the picture"), qsTr("Off")]
                        currentIndex: Math.max(0, styles.indexOf(Settings.titleStyle))
                        onActivated: Settings.titleStyle = styles[currentIndex]
                    }
                }
                Setting {
                    label: qsTr("Debug overlay")
                    note: qsTr("The preset and its file, frame rate and load, the graphics card, the tempo, and every level formulas can read.")
                    Toggle { checked: Settings.debug; onToggled: Settings.debug = checked }
                }
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: "Trance " + Qt.application.version
                font.pixelSize: Ui.tiny
                color: Ui.textFaint
            }
        }
    }
}
