pragma ComponentBehavior: Bound

import QtQuick
import QtCore
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import AeroLab 1.0

ApplicationWindow {
    id: root
    width: 1340
    height: 850
    minimumWidth: 1000
    minimumHeight: 680
    visible: true
    title: "AeroLab · " + qsTr("Wind tunnel")
    locale: Qt.locale(preferences.locale === "en" ? "en_US" : "ru_RU")
    color: "#0d1520"
    font.family: Qt.platform.os === "windows" ? "Segoe UI" : Application.font.family
    font.pixelSize: 14

    Settings {
        id: preferences
        category: "ui"
        property string locale: "ru"
    }

    function setLanguage(code) {
        preferences.locale = code
        // An empty uiLanguage restores the English source strings.
        Qt.uiLanguage = code === "en" ? "" : "ru"
    }

    property int shape: FlowView.Sphere
    property url stl
    property int quality: 0
    property int durationMode: 0
    property int cameraMode: 0
    property bool initialized: false
    readonly property var names: [qsTr("Sphere"), qsTr("Cube"), qsTr("Box"), "STL"]
    readonly property var resolutions: [10, 14, 20]
    readonly property bool ready: view.progress === 100 && !delay.running
    readonly property bool busy: view.running || delay.running
    readonly property bool slicing: slices.checked && slices.enabled
    readonly property bool isolated: slicing && isolate.checked
    onSlicingChanged: if (slicing && view.lineColor === FlowView.Uniform) view.lineColor = FlowView.Speed
    onIsolatedChanged: if (initialized) Qt.callLater(section.alignView)
    readonly property string fileName: decodeURIComponent(stl.toString().split("/").pop())
    readonly property string modelName: shape === FlowView.Stl ? fileName
                                          : shape === FlowView.Box ? qsTr("Rectangular box") : names[shape]
    readonly property var numbers: view.result
    readonly property string status: view.error ? qsTr("Error") : busy ? qsTr("Running %1%").arg(view.progress)
                                            : ready ? qsTr("Ready") : qsTr("Stopped")

    function format(value, digits) {
        if (!ready || value === undefined) return "—"
        if (value !== 0 && (Math.abs(value) < Math.pow(10, -digits) || Math.abs(value) >= 1e6))
            return value.toLocaleString(root.locale, "e", 2)
        return value.toLocaleString(root.locale, "f", digits)
    }
    function formatRange(minimum, maximum, digits) {
        const low = format(minimum, digits)
        const high = format(maximum, digits)
        return low === high ? low : low + " … " + high
    }
    function formatCoefficient(value) {
        if (!ready || value === undefined || numbers.steps === 0) return "—"
        // The solver normalizes all three forces by the projected area.
        const scale = referenceArea.value > 0 ? numbers.area / referenceArea.value : 1
        return format(value * scale, 3)
    }
    function run() {
        delay.stop()
        view.simulate(shape, stl, dimX.value, dimY.value, dimZ.value,
                      speed.value, azimuth.value, elevation.value, resolutions[quality],
                      refinement.checked ? FlowView.LocalRefinement : FlowView.UniformGrid,
                      [0, 6, 18][durationMode])
    }
    function change() {
        if (!initialized) return
        if (!delay.running) view.cancel()
        delay.restart()
    }
    function openStl(file) {
        stl = file
        shape = FlowView.Stl
        run()
    }

    Component.onCompleted: {
        setLanguage(preferences.locale === "en" ? "en" : "ru")
        initialized = true
        run()
    }

    Timer { id: delay; interval: 320; onTriggered: root.run() }
    FileDialog {
        id: fileDialog
        title: qsTr("Open a closed 3D model")
        nameFilters: ["STL (*.stl *.STL)"]
        onAccepted: root.openStl(selectedFile)
    }
    FileDialog {
        id: historyDialog
        title: qsTr("Save force history")
        fileMode: FileDialog.SaveFile
        nameFilters: ["CSV (*.csv)"]
        defaultSuffix: "csv"
        onAccepted: {
            if (!view.saveForceHistory(selectedFile)) historyError.open()
        }
    }
    MessageDialog {
        id: historyError
        title: qsTr("Save force history")
        text: qsTr("Could not save the force history. Check that the file is writable.")
    }
    FileDialog {
        id: gridFile
        title: qsTr("Save grid comparison")
        fileMode: FileDialog.SaveFile
        nameFilters: ["CSV (*.csv)"]
        defaultSuffix: "csv"
        onAccepted: if (!view.saveGridStudy(selectedFile)) gridSaveError.open()
    }
    MessageDialog {
        id: gridSaveError
        title: qsTr("Save grid comparison")
        text: qsTr("Could not save the grid comparison. Check that the file is writable.")
    }
    FileDialog {
        id: angleFile
        title: qsTr("Save angle sweep")
        fileMode: FileDialog.SaveFile
        nameFilters: ["CSV (*.csv)"]
        defaultSuffix: "csv"
        onAccepted: if (!view.saveAngleStudy(selectedFile)) angleSaveError.open()
    }
    MessageDialog {
        id: angleSaveError
        title: qsTr("Save angle sweep")
        text: qsTr("Could not save the report. Check that the file is writable.")
    }
    FileDialog {
        id: comparisonFile
        title: qsTr("Save A/B comparison")
        fileMode: FileDialog.SaveFile
        nameFilters: ["CSV (*.csv)"]
        defaultSuffix: "csv"
        onAccepted: if (!view.saveComparison(selectedFile)) comparisonSaveError.open()
    }
    MessageDialog {
        id: comparisonSaveError
        title: qsTr("Save A/B comparison")
        text: qsTr("Could not save the report. Check that the file is writable.")
    }
    MessageDialog {
        id: comparisonError
        title: qsTr("A/B comparison")
        text: qsTr("Could not compare these results. Check the reference area and finish the main simulation.")
    }
    FileDialog {
        id: validationFile
        title: qsTr("Save validation report")
        fileMode: FileDialog.SaveFile
        nameFilters: ["CSV (*.csv)"]
        defaultSuffix: "csv"
        onAccepted: if (!view.saveValidation(selectedFile)) validationSaveError.open()
    }
    MessageDialog {
        id: validationSaveError
        title: qsTr("Save validation report")
        text: qsTr("Could not save the report. Check that the file is writable.")
    }

    component Rule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: "#283648"
    }
    component Caption: Label {
        color: "#93a8c0"
        font.pixelSize: 11
        font.weight: Font.DemiBold
        font.letterSpacing: 1.4
    }
    component SimulationWarning: Label {
        width: Math.min(390, view.width - forceLegend.width - 86)
        wrapMode: Text.Wrap
        color: "#fac674"
        font.pixelSize: 13
    }
    component TimeMetric: ColumnLayout {
        id: metric
        required property string title
        required property var value
        required property var limit
        property bool percent: false
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        spacing: 3
        Label { Layout.fillWidth: true; text: metric.title; color: "#a9bdd5"; font.pixelSize: 12 }
        Label {
            Layout.fillWidth: true
            color: metric.value > metric.limit ? "#fac674" : "#68e5d6"
            font.pixelSize: 13
            font.weight: Font.DemiBold
            text: {
                if (!root.ready || metric.value === undefined) return ""
                if (metric.percent)
                    return root.format(100 * metric.value, 2) + "% / " + root.format(100 * metric.limit, 2) + "%"
                return root.format(metric.value, 4) + " / " + root.format(metric.limit, 2)
            }
        }
    }
    component Action: Button {
        id: item
        property bool highlight: false
        property bool filled: false
        Accessible.name: item.text
        hoverEnabled: true
        horizontalPadding: 13
        implicitHeight: 34
        background: Rectangle {
            radius: 7
            color: item.filled ? (item.hovered ? "#84efdd" : "#56dfcb")
                 : item.highlight ? "#194547" : item.hovered ? "#26394e" : "#192535"
            border.color: item.filled ? color : item.highlight ? "#38766f" : "#304055"
        }
        contentItem: Label {
            text: item.text
            color: item.filled ? "#082828" : item.highlight ? "#77ebda" : "#c2d0e0"
            font.pixelSize: 13
            font.weight: item.filled ? Font.DemiBold : Font.Medium
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
        }
    }
    component ColorButton: Action {
        required property int mode
        horizontalPadding: root.width < 1180 ? 5 : 12
        checkable: !root.slicing
        checked: view.lineColor === mode
        highlight: checked
        onClicked: view.lineColor = checked || root.slicing ? mode : FlowView.Uniform
    }
    component Toggle: AbstractButton {
        id: check
        Accessible.name: check.text
        checkable: true
        checked: true
        hoverEnabled: true
        implicitHeight: 30
        contentItem: Row {
            spacing: root.width < 1060 ? 5 : 8
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 29
                height: 16
                radius: 8
                color: check.checked ? "#2eaa9b" : "#3e4c60"
                Rectangle {
                    width: 12
                    height: 12
                    radius: 6
                    x: check.checked ? 15 : 2
                    y: 2
                    color: "#e5f4f8"
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                color: check.hovered ? "white" : "#c3d1e2"
                text: check.text
                font.pixelSize: 13
            }
        }
        opacity: enabled ? 1 : 0.48
    }
    component ForceRow: RowLayout {
        id: forceRow
        required property color tint
        required property string title
        required property var newtons
        spacing: 7
        Rectangle { implicitWidth: 9; implicitHeight: 9; radius: 5; color: forceRow.tint }
        Label {
            Layout.fillWidth: true
            text: forceRow.title
            font.pixelSize: 13
            color: "#c3d2e4"
        }
        Label {
            text: root.format(forceRow.newtons, 2) + " " + qsTr("N")
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: "#edf5ff"
        }
    }
    component Dimension: ColumnLayout {
        id: dimension
        required property string title
        required property real value
        signal edited()
        onValueChanged: if (!input.activeFocus) input.text = String(value)
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        spacing: 6
        Label {
            text: dimension.title
            color: "#afbed1"
            font.pixelSize: 13
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 36
            color: "#0e1723"
            radius: 6
            border.color: input.activeFocus ? "#59dece" : "#344358"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 9
                spacing: 2
                TextInput {
                    id: input
                    objectName: "dimensionInput"
                    Layout.fillWidth: true
                    color: "#e5eef7"
                    font.pixelSize: 14
                    Accessible.name: dimension.title
                    Component.onCompleted: text = String(dimension.value)
                    selectByMouse: true
                    clip: true
                    maximumLength: 6
                    validator: RegularExpressionValidator { regularExpression: /[0-9]*/ }
                    onEditingFinished: {
                        const updated = text ? Math.max(1, Math.min(100000, Number(text))) : dimension.value
                        text = String(updated)
                        if (updated !== dimension.value) {
                            dimension.value = updated
                            dimension.edited()
                        }
                    }
                    onAccepted: focus = false
                    onActiveFocusChanged: if (activeFocus) selectAll()
                }
                Label { text: qsTr("mm"); color: "#899db4"; font.pixelSize: 12 }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 64
            color: "#111c2a"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: 22
                spacing: 12
                Canvas {
                    implicitWidth: 39
                    implicitHeight: 34
                    onPaint: {
                        const c = getContext("2d")
                        c.reset()
                        c.lineWidth = 3.2
                        c.lineCap = "round"
                        for (let i = 0; i < 3; ++i) {
                            c.strokeStyle = i === 0 ? "#66ead7" : i === 1 ? "#42c5df" : "#469bf2"
                            c.beginPath()
                            c.moveTo(3 + 3*i, 14 + i*7)
                            c.bezierCurveTo(22, 14+i*7, 16, 5+i*7, 36-3*i, 5+i*7)
                            c.stroke()
                        }
                    }
                }
                Label { text: "AeroLab"; color: "#f5f8fc"; font.pixelSize: 23; font.weight: Font.DemiBold }
                Rectangle {
                    visible: subtitle.visible
                    Layout.leftMargin: 9
                    Layout.rightMargin: 9
                    implicitWidth: 1
                    implicitHeight: 23
                    color: "#334355"
                }
                Label {
                    id: subtitle
                    visible: root.width >= 1200
                    text: qsTr("Wind tunnel")
                    color: "#a9bace"
                    font.pixelSize: 15
                }
                Item { Layout.fillWidth: true }
                Action {
                    id: validationButton
                    objectName: "showValidation"
                    text: qsTr("Validation")
                    enabled: !root.busy && !view.studying && !view.sweeping
                    opacity: enabled ? 1 : 0.48
                    onClicked: validationDialog.open()
                    onEnabledChanged: if (!enabled) validationDialog.close()
                }
                Action {
                    id: compareButton
                    objectName: "compareGrids"
                    text: qsTr("Compare grids")
                    enabled: root.ready && root.numbers.steps > 0 && !view.sweeping && !view.validating
                    opacity: enabled ? 1 : 0.48
                    onClicked: {
                        if (!view.gridStudy.rows) view.startGridStudy(root.resolutions)
                        gridDialog.open()
                    }
                    onEnabledChanged: if (!enabled) gridDialog.close()
                    ToolTip.visible: hovered && enabled
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Reuse this run and compute the other two resolutions with the same settings.")
                }
                Action {
                    id: historyButton
                    objectName: "showForceHistory"
                    text: qsTr("Force history")
                    enabled: root.ready && root.numbers.forceSamples > 0
                    opacity: enabled ? 1 : 0.48
                    onClicked: historyPlot.open()
                    onEnabledChanged: if (!enabled) historyPlot.close()
                }
                Action {
                    objectName: "saveForceHistory"
                    text: "CSV"
                    Accessible.name: qsTr("Save force history")
                    enabled: historyButton.enabled
                    opacity: enabled ? 1 : 0.48
                    ToolTip.visible: hovered && enabled
                    ToolTip.delay: 500
                    ToolTip.text: qsTr("Save %1 samples of drag, side force and lift over time.")
                        .arg(root.numbers.forceSamples || 0)
                    onClicked: historyDialog.open()
                }
                RowLayout {
                    spacing: 4
                    Repeater {
                        model: ["ru", "en"]
                        Action {
                            required property string modelData
                            objectName: "language_" + modelData
                            text: modelData === "ru" ? "Русский" : "English"
                            highlight: preferences.locale === modelData
                            Accessible.checked: highlight
                            onClicked: root.setLanguage(modelData)
                        }
                    }
                }
                Rectangle {
                    Layout.leftMargin: 3
                    Layout.rightMargin: 3
                    implicitWidth: 1
                    implicitHeight: 23
                    color: "#334355"
                }
                Action { objectName: "aboutButton"; text: qsTr("About the simulation"); onClicked: info.open() }
            }
        }
        Rule {}
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                Layout.preferredWidth: 328
                Layout.fillHeight: true
                color: "#121d2b"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 13
                    ScrollView {
                        id: scroller
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        ColumnLayout {
                            width: scroller.availableWidth
                            spacing: 5
                            RowLayout {
                                Layout.fillWidth: true
                                Caption { text: qsTr("GEOMETRY") }
                                Item { Layout.fillWidth: true }
                                Action {
                                    id: baselineButton
                                    objectName: "compareModels"
                                    text: view.hasBaseline ? qsTr("Compare A/B") : qsTr("Save as A")
                                    highlight: view.hasBaseline
                                    implicitHeight: 29
                                    horizontalPadding: 9
                                    enabled: root.ready && root.numbers.steps > 0 && !view.studying
                                        && !view.sweeping && !view.validating
                                    opacity: enabled ? 1 : 0.48
                                    ToolTip.visible: hovered && enabled
                                    ToolTip.delay: 500
                                    ToolTip.text: view.hasBaseline ? qsTr("Compare the current result B with the saved model A.")
                                        : qsTr("Keep this run and its completed sweep points while you change the model.")
                                    onClicked: {
                                        if (!view.hasBaseline) {
                                            if (!view.pinBaseline(referenceArea.value)) comparisonError.open()
                                            return
                                        }
                                        const result = view.comparison()
                                        if (!result.a) {
                                            comparisonError.open()
                                            return
                                        }
                                        comparisonDialog.values = result
                                        comparisonDialog.open()
                                    }
                                    onEnabledChanged: if (!enabled) comparisonDialog.close()
                                }
                                Action {
                                    objectName: "clearBaseline"
                                    visible: view.hasBaseline
                                    text: "×"
                                    implicitHeight: 29
                                    horizontalPadding: 9
                                    Accessible.name: qsTr("Clear A")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Clear A")
                                    onClicked: view.clearBaseline()
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 7
                                Repeater {
                                    model: root.names
                                    ShapeButton {
                                        required property int index
                                        required property string modelData
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 1
                                        shape: index
                                        text: modelData
                                        selected: root.shape === index
                                        objectName: "shape" + index
                                        onClicked: {
                                            if (index === FlowView.Stl) fileDialog.open()
                                            else if (root.shape !== index) {
                                                root.shape = index
                                                root.run()
                                            }
                                        }
                                    }
                                }
                            }
                            Label {
                                visible: root.shape === FlowView.Stl
                                text: root.fileName
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                color: "#6de6d4"
                                font.pixelSize: 13
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Dimension {
                                    id: dimX
                                    title: [qsTr("Diameter"), qsTr("Edge length"), "X",
                                            qsTr("Largest dimension")][root.shape]
                                    value: 500
                                    onEdited: root.change()
                                }
                                Dimension {
                                    id: dimY
                                    title: "Y"
                                    value: 300
                                    visible: root.shape === FlowView.Box
                                    onEdited: root.change()
                                }
                                Dimension {
                                    id: dimZ
                                    title: "Z"
                                    value: 200
                                    visible: root.shape === FlowView.Box
                                    onEdited: root.change()
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    id: areaLabel
                                    Layout.fillWidth: true
                                    text: qsTr("Reference area")
                                    color: "#afbed1"
                                    font.pixelSize: 13
                                }
                                TextField {
                                    id: referenceArea
                                    objectName: "referenceArea"
                                    Accessible.name: areaLabel.text
                                    property real value: 0
                                    readonly property string decimalPoint: root.locale.decimalPoint
                                    Layout.preferredWidth: 120
                                    implicitHeight: 32
                                    horizontalAlignment: TextInput.AlignRight
                                    selectByMouse: true
                                    maximumLength: 16
                                    color: "#e5eef7"
                                    placeholderText: qsTr("Auto")
                                    placeholderTextColor: "#94abc5"
                                    validator: RegularExpressionValidator { regularExpression: /[0-9]*[.,]?[0-9]*/ }
                                    background: Rectangle {
                                        color: "#0e1723"
                                        radius: 6
                                        border.color: referenceArea.activeFocus ? "#59dece" : "#344358"
                                    }
                                    onEditingFinished: {
                                        const area = Number(text.replace(",", "."))
                                        value = area > 0 && Number.isFinite(area) ? area : 0
                                        text = value ? text.replace(/[.,]/, decimalPoint) : ""
                                    }
                                    onAccepted: focus = false
                                    onDecimalPointChanged: text = text.replace(/[.,]/, decimalPoint)
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 500
                                    ToolTip.text: qsTr("Leave blank to use the projected area for Cd, Cl and Cy.")
                                }
                                Label { text: qsTr("m²"); color: "#97a9be"; font.pixelSize: 13 }
                            }
                            Rule { Layout.topMargin: 5; Layout.bottomMargin: 4 }
                            RowLayout {
                                Layout.fillWidth: true
                                Caption { text: qsTr("AIRFLOW") }
                                Item { Layout.fillWidth: true }
                                Action {
                                    objectName: "showAngleStudy"
                                    text: qsTr("Angle sweep")
                                    implicitHeight: 29
                                    enabled: root.ready && root.numbers.steps > 0 && !view.studying && !view.validating
                                    opacity: enabled ? 1 : 0.48
                                    onClicked: angleDialog.open()
                                    onEnabledChanged: if (!enabled) angleDialog.close()
                                }
                            }
                            Parameter {
                                id: speed
                                objectName: "speed"
                                Layout.fillWidth: true
                                title: qsTr("Speed")
                                suffix: qsTr("m/s")
                                value: 12
                                minimum: 0
                                maximum: 70
                                decimals: 1
                                onEdited: root.change()
                            }
                            Parameter {
                                id: azimuth
                                objectName: "azimuth"
                                Layout.fillWidth: true
                                title: qsTr("Azimuth")
                                suffix: "°"
                                value: 0
                                minimum: -180
                                maximum: 180
                                onEdited: root.change()
                            }
                            Parameter {
                                id: elevation
                                objectName: "elevation"
                                Layout.fillWidth: true
                                title: qsTr("Elevation")
                                suffix: "°"
                                value: 0
                                minimum: -90
                                maximum: 90
                                onEdited: root.change()
                            }
                            Rule { Layout.topMargin: 4; Layout.bottomMargin: 3 }
                            Caption { text: qsTr("GRID RESOLUTION") }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: [qsTr("Fast"), qsTr("Medium"), qsTr("Fine")]
                                    Action {
                                        required property string modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 1
                                        horizontalPadding: 4
                                        text: modelData
                                        highlight: root.quality === index
                                        onClicked: {
                                            root.quality = index
                                            root.run()
                                        }
                                    }
                                }
                            }
                            Toggle {
                                id: refinement
                                objectName: "refinementToggle"
                                text: qsTr("Local refinement ×2")
                                checked: false
                                onClicked: root.run()
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Halve the cell size around the model and in the near wake. This increases memory use and run time.")
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: {
                                    const n = root.resolutions[root.quality]
                                    const length = view.tunnelLength * n
                                    const width = view.tunnelWidth * n
                                    const label = refinement.checked ? qsTr("%1 cells per model length").arg(2 * n)
                                        : length + " × " + width + " × " + width
                                    const count = refinement.checked ? root.numbers.cells : length * width * width
                                    if (count === undefined) return label
                                    return label + "   ·   " + qsTr("%1 nodes").arg(count.toLocaleString(root.locale, "f", 0))
                                }
                                color: "#8da2ba"
                                font.pixelSize: 12
                            }
                            Rule { Layout.topMargin: 4; Layout.bottomMargin: 3 }
                            Caption { text: qsTr("RUN LENGTH") }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: [qsTr("Fixed"), qsTr("Auto ×2"), qsTr("Auto ×4")]
                                    Action {
                                        required property string modelData
                                        required property int index
                                        objectName: "durationMode" + index
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 1
                                        horizontalPadding: 4
                                        text: modelData
                                        highlight: root.durationMode === index
                                        onClicked: {
                                            root.durationMode = index
                                            root.run()
                                        }
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 500
                                        ToolTip.text: qsTr("Auto extends the fixed run until steady flow checks pass or the selected step limit is reached.")
                                    }
                                }
                            }
                        }
                    }
                    Action {
                        id: runButton
                        objectName: "runButton"
                        Layout.fillWidth: true
                        implicitHeight: 45
                        filled: !view.running
                        text: view.running ? qsTr("Stop simulation")
                                           : root.ready ? qsTr("Run again") : qsTr("Run simulation")
                        onClicked: {
                            if (view.running) view.cancel()
                            else root.run()
                        }
                    }
                }
            }
            Rectangle { Layout.fillHeight: true; implicitWidth: 1; color: "#2b3849" }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 58
                    color: "#111c2a"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: root.width < 1060 ? 14 : 21
                        anchors.rightMargin: root.width < 1060 ? 14 : 20
                        spacing: width < 690 ? 5 : width < 810 ? 10 : 18
                        Toggle { id: lines; text: qsTr("Streamlines"); objectName: "linesToggle"; enabled: !root.isolated }
                        Toggle { id: motion; text: qsTr("Animation"); objectName: "motionToggle"; enabled: lines.checked && !root.isolated }
                        RowLayout {
                            spacing: 4
                            enabled: lines.checked || root.slicing
                            opacity: enabled ? 1 : 0.48
                            ColorButton {
                                id: speedColor
                                objectName: "speedToggle"
                                text: qsTr("Speed")
                                mode: FlowView.Speed
                            }
                            ColorButton {
                                id: spin
                                objectName: "spinToggle"
                                text: qsTr("Vorticity")
                                mode: FlowView.Vorticity
                            }
                            ColorButton {
                                id: pressure
                                objectName: "pressureToggle"
                                text: qsTr("Pressure")
                                mode: FlowView.Pressure
                            }
                            ColorButton {
                                id: cp
                                objectName: "cpToggle"
                                text: "Cₚ"
                                mode: FlowView.PressureCoefficient
                                Accessible.name: qsTr("Pressure coefficient")
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: Accessible.name
                            }
                        }
                        Item { Layout.fillWidth: true }
                        RowLayout {
                            spacing: 5
                            Repeater {
                                model: ["3D", qsTr("Side"), qsTr("Top")]
                                Action {
                                    required property string modelData
                                    required property int index
                                    text: modelData
                                    horizontalPadding: root.width < 1180 ? 7 : 13
                                    highlight: !root.isolated && root.cameraMode === index
                                    objectName: "camera" + index
                                    onClicked: {
                                        isolate.checked = false
                                        root.cameraMode = index
                                        view.camera(index)
                                    }
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Reset to %1 view").arg(index === 0 ? modelData : modelData.toLowerCase())
                                }
                            }
                        }
                    }
                }
                Rule {}
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    FlowView {
                        id: view
                        anchors.fill: parent
                        objectName: "flowView"
                        focus: true
                        linesVisible: lines.checked
                        gridVisible: grid.checked
                        animationEnabled: motion.checked
                        forcesVisible: forces.checked
                        resultantVisible: resultant.checked
                        sliceVisible: root.slicing
                        sliceOnly: root.isolated
                        slicePlane: section.plane
                        sliceOffset: section.offset
                        onSliceProbed: function(values) { probe.values = values }
                        onDisplayChanged: if (root.initialized) probe.values = ({})
                        FrameAnimation {
                            running: view.hasLines && view.linesVisible && view.animationEnabled && view.visible
                                     && !root.isolated
                                     && root.visible && root.visibility !== Window.Minimized
                                     && !historyPlot.visible && !gridDialog.visible && !validationDialog.visible
                                     && !angleDialog.visible
                                     && !comparisonDialog.visible
                            onTriggered: view.advanceFlow(frameTime)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: root.slicing
                        hoverEnabled: true
                        acceptedButtons: Qt.NoButton
                        cursorShape: Qt.CrossCursor
                        onPositionChanged: function(mouse) { view.probeSlice(mouse.x / width, mouse.y / height) }
                        onExited: view.probeSlice(-1, -1)
                    }
                    Rectangle {
                        width: parent.width * view.progress / 100
                        height: 3
                        color: "#59dcc8"
                        visible: view.running
                    }
                    Rectangle {
                        anchors.fill: description
                        visible: description.visible
                        anchors.margins: -9
                        color: "#cc121f2e"
                        radius: 7
                    }
                    Column {
                        id: description
                        visible: !root.isolated
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: 23
                        spacing: 4
                        Row {
                            spacing: 12
                            Label {
                                text: root.modelName
                                width: Math.min(implicitWidth, 450, view.width - forceLegend.width - statusBadge.width - 86)
                                elide: Text.ElideMiddle
                                color: "#edf5ff"
                                font.pixelSize: 20
                                font.weight: Font.DemiBold
                            }
                            Rectangle {
                                id: statusBadge
                                anchors.verticalCenter: parent.verticalCenter
                                color: "#b00f1a28"
                                height: 26
                                radius: 13
                                width: statusLine.implicitWidth + 20
                                Row {
                                    id: statusLine
                                    anchors.centerIn: parent
                                    spacing: 8
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 7
                                        height: 7
                                        radius: 4
                                        color: view.error ? "#ff8669" : root.ready ? "#5cdec2" : "#fac674"
                                    }
                                    Label { text: root.status; font.pixelSize: 13; color: "#cfdceb" }
                                }
                            }
                        }
                        Label {
                            text: qsTr("%1 m/s    ·    %2° azimuth    ·    %3° elevation")
                                .arg(speed.value.toLocaleString(root.locale, "f", 1))
                                .arg(azimuth.value).arg(elevation.value)
                            color: "#a1b6ce"
                            font.pixelSize: 13
                        }
                        SimulationWarning {
                            objectName: "stlResolutionWarning"
                            visible: view.stlResolutionWarning
                            text: qsTr("The grid may miss thin features or channels. Try a finer grid or local refinement.")
                        }
                        SimulationWarning {
                            objectName: "thinBoxWarning"
                            visible: root.ready && root.numbers.thinBoxCells !== undefined
                            text: qsTr("The box is only %1 cells thick. Check a finer grid.")
                                .arg(root.format(root.numbers.thinBoxCells, 2))
                        }
                        SimulationWarning {
                            objectName: "viscosityRoundingWarning"
                            visible: root.ready && root.numbers.baseViscosityError !== undefined
                            text: {
                                if (!visible) return ""
                                const base = root.format(100 * root.numbers.baseViscosityError, 1)
                                if (root.numbers.fineViscosityError === undefined)
                                    return qsTr("Rounding changed molecular viscosity by %1%. Try a higher grid resolution.").arg(base)
                                return qsTr("Rounding changed molecular viscosity by %1% on the base grid and %2% on the fine grid. Try a higher base resolution.")
                                    .arg(base).arg(root.format(100 * root.numbers.fineViscosityError, 1))
                            }
                        }
                        SimulationWarning {
                            objectName: "timeConvergence"
                            visible: root.ready && root.numbers.steady !== undefined
                            color: root.numbers.steady ? "#68e5d6" : "#fac674"
                            text: {
                                if (root.numbers.steady) return qsTr("Steady flow criteria met")
                                const state = root.numbers.forceStatisticsStable
                                    ? qsTr("Force statistics stable. Steady flow unconfirmed.")
                                    : qsTr("Force statistics still changing.")
                                return root.numbers.stepLimitReached ? qsTr("Step limit reached. %1").arg(state) : state
                            }
                        }
                        SimulationWarning {
                            objectName: "dragDriftWarning"
                            visible: root.ready && root.numbers.dragDriftWarning === true
                            text: qsTr("Mean drag shifted from %1 to %2 N across the averaging window. Check the force history.")
                                .arg(root.format(root.numbers.firstDragMean, 3))
                                .arg(root.format(root.numbers.secondDragMean, 3))
                        }
                        SimulationWarning {
                            objectName: "dragOscillationWarning"
                            visible: root.ready && root.numbers.dragOscillationWarning === true
                            text: qsTr("Drag changes sharply between steps. Numerical oscillations may inflate σ. Compare grid resolutions.")
                        }
                        Label {
                            objectName: "pressureRange"
                            visible: root.ready
                            text: qsTr("Static pressure  p − p∞   %1 Pa")
                                .arg(root.formatRange(root.numbers.pressureMin, root.numbers.pressureMax, 2))
                            color: "#c3d2e4"
                            font.pixelSize: 13
                        }
                        Label {
                            objectName: "cpRange"
                            visible: root.ready
                            text: qsTr("Pressure coefficient  Cₚ   %1")
                                .arg(root.formatRange(root.numbers.cpMin, root.numbers.cpMax, 3))
                            color: "#c3d2e4"
                            font.pixelSize: 13
                        }
                    }
                    Rectangle {
                        anchors.fill: forceLegend
                        visible: forceLegend.visible
                        anchors.margins: -9
                        color: "#e6121f2e"
                        radius: 7
                    }
                    ColumnLayout {
                        id: forceLegend
                        visible: !root.isolated
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 23
                        width: Math.max(184, implicitWidth)
                        spacing: 4
                        RowLayout {
                            spacing: 12
                            Toggle {
                                id: forces
                                objectName: "forcesToggle"
                                text: qsTr("Forces")
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                                ToolTip.text: qsTr("Arrows start at the center of the model's bounding box and share one scale per simulation.")
                            }
                            Item { Layout.fillWidth: true }
                            Toggle {
                                id: resultant
                                objectName: "resultantToggle"
                                text: qsTr("Total")
                                checked: false
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                                ToolTip.text: qsTr("Show the vector sum of drag, lift and side force.")
                            }
                        }
                        ForceRow {
                            visible: root.ready && forces.checked
                            tint: "#ff524a"
                            title: qsTr("Drag")
                            newtons: root.numbers.force
                        }
                        ForceRow {
                            visible: root.ready && forces.checked
                            tint: "#26e675"
                            title: qsTr("Lift")
                            newtons: root.numbers.lift
                        }
                        ForceRow {
                            visible: root.ready && forces.checked
                            tint: "#3382ff"
                            title: qsTr("Side force")
                            newtons: root.numbers.sideForce
                        }
                        ForceRow {
                            objectName: "resultantRow"
                            visible: root.ready && resultant.checked
                            tint: "#ffd442"
                            title: qsTr("Resultant")
                            newtons: root.numbers.resultant
                        }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: !!view.error
                        color: "#301f24"
                        radius: 9
                        border.color: "#8f5149"
                        width: Math.min(parent.width - 90, 460)
                        height: failure.implicitHeight + 32
                        FlowError {
                            id: failure
                            objectName: "flowError"
                            anchors.centerIn: parent
                            width: parent.width - 34
                            code: view.error
                            color: "#ffc4af"
                            wrapMode: Text.Wrap
                        }
                    }
                    Rectangle {
                        anchors.fill: legend
                        anchors.margins: -9
                        visible: legend.visible
                        color: "#c80e1825"
                        radius: 7
                    }
                    Column {
                        id: legend
                        readonly property bool pressureScale: pressure.checked || cp.checked
                        visible: (root.slicing || (lines.checked && view.hasLines))
                                 && (spin.checked || speedColor.checked || (pressure.checked && root.numbers.pressureLimit > 0)
                                     || (cp.checked && root.numbers.cpMin !== undefined))
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.margins: 23
                        spacing: 7
                        Label {
                            objectName: "legendTitle"
                            text: speedColor.checked ? qsTr("Speed, m/s") : cp.checked ? qsTr("Pressure coefficient  Cₚ")
                                  : pressure.checked ? qsTr("Static pressure  p − p∞, Pa") : qsTr("Vorticity  |ω| L / U")
                            color: "#c3d2e4"
                            font.pixelSize: 12
                        }
                        Rectangle {
                            width: 198
                            height: 5
                            radius: 3
                            gradient: speedColor.checked ? speedGradient : legend.pressureScale ? pressureGradient : spinGradient
                            Gradient {
                                id: speedGradient
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#1a2463" }
                                GradientStop { position: 1/3; color: "#1f73e8" }
                                GradientStop { position: 2/3; color: "#1fccb5" }
                                GradientStop { position: 5/6; color: "#fcd659" }
                                GradientStop { position: 1; color: "#ff5936" }
                            }
                            Gradient {
                                id: pressureGradient
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#335cff" }
                                GradientStop { position: 0.35; color: "#30adff" }
                                GradientStop { position: 0.5; color: "#9cb2c9" }
                                GradientStop { position: 0.65; color: "#ffab42" }
                                GradientStop { position: 1; color: "#ff4733" }
                            }
                            Gradient {
                                id: spinGradient
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#2eadfa" }
                                GradientStop { position: 0.143; color: "#3be0e0" }
                                GradientStop { position: 0.486; color: "#fccc59" }
                                GradientStop { position: 1; color: "#ff5936" }
                            }
                        }
                        Item {
                            id: legendTicks
                            width: 198
                            height: 15
                            Repeater {
                                model: speedColor.checked ? [0, 0.5, 1, 1.5].map(factor =>
                                           (factor * (root.numbers.speed || speed.value)).toLocaleString(root.locale, "g", 4)
                                           + (factor === 1.5 ? "+" : ""))
                                    : cp.checked ? ["≤ −1", "0", "≥ 1"] : pressure.checked
                                    ? [root.format(-root.numbers.pressureLimit, 2), "0", root.format(root.numbers.pressureLimit, 2)]
                                    : ["0", "1", "2", (3.5).toLocaleString(root.locale, "f", 1) + "+"]
                                Label {
                                    required property string modelData
                                    required property int index
                                    text: modelData
                                    readonly property real fraction: legend.pressureScale ? index / 2
                                        : speedColor.checked ? index / 3 : index === 3 ? 1 : index / 3.5
                                    x: Math.max(0, Math.min(legendTicks.width - width, fraction * legendTicks.width - width / 2))
                                    color: "#a5b8d0"
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                    Rectangle {
                        id: probe
                        property var values: ({})
                        objectName: "sliceProbe"
                        visible: root.slicing
                        anchors.right: view.right
                        anchors.bottom: viewTools.top
                        anchors.bottomMargin: 8
                        anchors.rightMargin: 14
                        width: probeReadout.implicitWidth + 20
                        height: probeReadout.implicitHeight + 14
                        color: "#ec0e1825"
                        radius: 7
                        Label {
                            id: probeReadout
                            anchors.centerIn: parent
                            color: "#cde1f1"
                            font.pixelSize: 12
                            text: probe.values.speed === undefined ? qsTr("Move the pointer over the slice")
                                : qsTr("%1 m/s   ·   %2 Pa   ·   Cₚ %3   ·   |ω| L/U %4")
                                    .arg(root.format(probe.values.speed, 2)).arg(root.format(probe.values.pressure, 2))
                                    .arg(root.format(probe.values.cp, 3)).arg(root.format(probe.values.vorticity, 2))
                        }
                    }
                    Rectangle {
                        anchors.fill: viewTools
                        anchors.margins: -6
                        color: "#d90e1825"
                        radius: 7
                    }
                    RowLayout {
                        id: viewTools
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 20
                        spacing: 14
                        Label {
                            visible: !root.slicing && view.width > 800
                            text: qsTr("Drag to rotate       Scroll to zoom")
                            color: "#9cb1c8"
                            font.pixelSize: 12
                        }
                        Toggle { id: grid; text: qsTr("Grid"); objectName: "gridToggle"; enabled: !root.isolated }
                        Action {
                            id: slices
                            objectName: "sliceToggle"
                            text: qsTr("Flow slice")
                            enabled: root.ready && root.numbers.steps > 0
                            opacity: enabled ? 1 : 0.48
                            checkable: true
                            highlight: checked
                            onClicked: if (!checked) isolate.checked = false
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            ToolTip.text: qsTr("Inspect the final flow field after a run at positive speed.")
                        }
                    }
                    DropArea {
                        anchors.fill: parent
                        onDropped: function(drop) {
                            if (drop.hasUrls && /\.stl$/i.test(drop.urls[0].toString())) {
                                root.openStl(drop.urls[0])
                                drop.acceptProposedAction()
                            }
                        }
                    }
                }
                Rectangle {
                    id: section
                    property int plane: FlowView.XZ
                    property real offset: 0
                    readonly property bool transverse: plane === FlowView.YZ
                    readonly property string normal: transverse ? "X" : plane === FlowView.XY ? "Z" : "Y"
                    visible: root.slicing
                    Layout.fillWidth: true
                    implicitHeight: 52
                    color: "#162435"
                    function alignView() {
                        view.camera(root.isolated ? 3 : root.cameraMode)
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 10
                        RowLayout {
                            spacing: 4
                            Repeater {
                                model: ["XY", "XZ", "YZ"]
                                Action {
                                    required property string modelData
                                    required property int index
                                    readonly property int plane: [FlowView.XY, FlowView.XZ, FlowView.YZ][index]
                                    objectName: "slice" + modelData
                                    text: modelData
                                    horizontalPadding: 10
                                    highlight: section.plane === plane
                                    Accessible.checked: highlight
                                    onClicked: {
                                        section.offset = 0
                                        section.plane = plane
                                        if (root.isolated) Qt.callLater(section.alignView)
                                    }
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 500
                                    ToolTip.text: qsTr("Flow axes rotate with the wind. X follows the inlet flow.")
                                }
                            }
                        }
                        Label {
                            objectName: "sliceDistance"
                            text: section.normal + " = " + section.offset.toLocaleString(root.locale, "f", 2) + " L"
                            Layout.preferredWidth: 90
                            color: "#cde1f1"
                            font.pixelSize: 13
                        }
                        Slider {
                            id: sliceSlider
                            objectName: "sliceSlider"
                            Accessible.name: qsTr("Slice position")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 80
                            from: section.transverse ? 1 - view.tunnelLength / 2 : -view.tunnelWidth / 2
                            to: section.transverse ? 1 + view.tunnelLength / 2 : view.tunnelWidth / 2
                            stepSize: 0.01
                            value: section.offset
                            onMoved: section.offset = Math.round(value * 100) / 100
                            ToolTip.visible: hovered || pressed
                            ToolTip.text: qsTr("%1 mm from the model center")
                                .arg(root.format(section.offset * (root.numbers.length || 0) * 1000, 1))
                            background: Rectangle {
                                x: sliceSlider.leftPadding
                                y: (sliceSlider.height - height) / 2
                                width: sliceSlider.availableWidth
                                height: 4
                                radius: 2
                                color: "#3d5268"
                                Rectangle {
                                    x: (parent.width - width) * (-sliceSlider.from / (sliceSlider.to - sliceSlider.from))
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 2
                                    height: 12
                                    color: "#9bb6cb"
                                }
                            }
                            handle: Rectangle {
                                x: sliceSlider.leftPadding + sliceSlider.visualPosition * (sliceSlider.availableWidth - width)
                                y: (sliceSlider.height - height) / 2
                                width: 15
                                height: 15
                                radius: 8
                                color: sliceSlider.pressed ? "white" : "#68e5d6"
                            }
                        }
                        Action {
                            objectName: "sliceCenter"
                            text: qsTr("Center")
                            onClicked: section.offset = 0
                        }
                        Action {
                            id: isolate
                            objectName: "sliceOnly"
                            text: qsTr("Slice only")
                            checkable: true
                            highlight: checked
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            ToolTip.text: qsTr("Face the slice and hide the model, streamlines, grid and forces.")
                        }
                    }
                }
                Rule {}
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 154
                    color: "#111c2a"
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 23
                        anchors.rightMargin: 23
                        anchors.topMargin: 17
                        anchors.bottomMargin: 16
                        spacing: 9
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 15
                            Metric {
                                objectName: "dragMetric"
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                primary: true
                                title: qsTr("Drag force")
                                value: root.format(root.numbers.force, 2)
                                unit: qsTr("N")
                                detail: "Cd   " + root.formatCoefficient(root.numbers.cd)
                            }
                            Metric {
                                objectName: "liftMetric"
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                title: qsTr("Lift")
                                value: root.format(root.numbers.lift, 2)
                                unit: qsTr("N")
                                detail: "Cl   " + root.formatCoefficient(root.numbers.cl)
                            }
                            Metric {
                                objectName: "sideMetric"
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                title: qsTr("Side force")
                                value: root.format(root.numbers.sideForce, 2)
                                unit: qsTr("N")
                                detail: "Cy   " + root.formatCoefficient(root.numbers.cy)
                            }
                            Metric {
                                objectName: "ratioMetric"
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                title: qsTr("Lift-to-drag ratio")
                                value: root.format(root.numbers.liftToDrag, 3)
                                detail: "L/D = Cl / Cd"
                            }
                        }
                        Rule {}
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 15
                            Label {
                                id: estimate
                                visible: parent.width >= 900
                                text: qsTr("Estimate  ·  LBM D3Q19  ·  ρ = %1 kg/m³")
                                    .arg(view.airDensity.toLocaleString(root.locale, "f", 3))
                                color: "#8fa4bf"
                                font.pixelSize: 12
                            }
                            Item { Layout.fillWidth: true; visible: estimate.visible }
                            Label {
                                text: qsTr("Projected area") + "  " + root.format(root.numbers.area, 4) + " " + qsTr("m²")
                                color: "#8fa4bf"
                                font.pixelSize: 12
                            }
                            Label {
                                text: (estimate.visible ? qsTr("Reynolds number") : "Re") + "  " + root.format(root.numbers.re, 0)
                                color: "#8fa4bf"
                                font.pixelSize: 12
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: root.ready && root.numbers.steps > 0
                                    ? qsTr("Steps %1   ·   Drag σ %2 N")
                                        .arg(root.format(root.numbers.steps, 0))
                                        .arg(root.format(root.numbers.rms, 2)) : ""
                                color: "#8fa4bf"
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: comparisonDialog
        property var values: ({})
        property bool curves: false
        readonly property bool canPlot: !!values.aRows && values.aRows.length >= 2
        anchors.centerIn: parent
        modal: true
        width: Math.min(1080, root.width - 40)
        height: Math.min(716, root.height - 32)
        padding: 20
        closePolicy: Popup.CloseOnEscape
        onClosed: {
            curves = false
            values = ({})
        }
        background: Rectangle { radius: 13; color: "#182535"; border.color: "#3f5166" }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Label {
                    objectName: "comparisonTitle"
                    text: qsTr("A/B comparison")
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    color: "#edf6ff"
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    color: "#b9cbdf"
                    text: qsTr("Common area from A  ·  %1 m²")
                        .arg((comparisonDialog.values.referenceArea || 0).toLocaleString(root.locale, "g", 6))
                }
                Action {
                    objectName: "comparisonRuns"
                    text: qsTr("Main runs")
                    highlight: !comparisonDialog.curves
                    onClicked: comparisonDialog.curves = false
                }
                Action {
                    objectName: "comparisonSweeps"
                    text: qsTr("Angle sweeps")
                    enabled: comparisonDialog.canPlot
                    opacity: enabled ? 1 : 0.48
                    highlight: comparisonDialog.curves
                    onClicked: comparisonDialog.curves = true
                }
            }
            Loader {
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: comparisonDialog.visible && !!comparisonDialog.values.a
                sourceComponent: comparisonDialog.curves ? comparisonPlot : comparisonTable
            }
            Component {
                id: comparisonTable
                ComparisonReport {
                    objectName: "comparisonReport"
                    values: comparisonDialog.values
                    numberLocale: root.locale
                    shapeNames: root.names
                }
            }
            Component {
                id: comparisonPlot
                AngleReport {
                    objectName: "comparisonPlot"
                    rows: comparisonDialog.values.bRows
                    baselineRows: comparisonDialog.values.aRows
                    numberLocale: root.locale
                    elevation: comparisonDialog.values.a.axis === FlowView.Elevation
                    first: 0
                    step: 1
                    count: rows.length
                    running: false
                    progress: 100
                    mode: 3
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Action {
                    objectName: "saveComparison"
                    text: qsTr("Export CSV")
                    onClicked: comparisonFile.open()
                }
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "replaceBaseline"
                    text: qsTr("Replace A with B")
                    onClicked: {
                        if (view.pinBaseline(referenceArea.value)) comparisonDialog.close()
                        else comparisonError.open()
                    }
                }
                Action {
                    objectName: "closeComparison"
                    text: qsTr("Close")
                    filled: true
                    onClicked: comparisonDialog.close()
                }
            }
        }
    }

    Dialog {
        id: angleDialog
        property int axis: FlowView.Elevation
        readonly property bool tilt: axis === FlowView.Elevation
        readonly property int limit: tilt ? 90 : 180
        readonly property real area: referenceArea.value || root.numbers.area || 0
        readonly property int count: view.angleCount(axis, sweepFirst.value, sweepLast.value, sweepStep.value, area)
        readonly property var study: view.angleStudy
        readonly property bool matches: study.axis === axis && study.first === sweepFirst.value
            && study.last === sweepLast.value && study.step === sweepStep.value && study.referenceArea === area
        readonly property int completed: angleReport.rows.length
        anchors.centerIn: parent
        modal: true
        width: Math.min(1080, root.width - 40)
        height: Math.min(736, root.height - 32)
        padding: 20
        closePolicy: Popup.CloseOnEscape
        onClosed: view.cancelAngleStudy()
        background: Rectangle { radius: 13; color: "#182535"; border.color: "#3f5166" }

        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label {
                    objectName: "angleStudyTitle"
                    text: qsTr("Angle sweep")
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    color: "#edf6ff"
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    text: root.modelName + "   ·   " + speed.formattedValue + " " + qsTr("m/s")
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: "#a9bdd5"
                }
                Label {
                    objectName: "sweepArea"
                    color: "#b9cbdf"
                    text: (referenceArea.value ? qsTr("Fixed reference area %1 m²")
                                               : qsTr("Fixed at original projection %1 m²"))
                        .arg(angleDialog.area.toLocaleString(root.locale, "g", 6))
                }
            }
            RowLayout {
                Layout.fillWidth: true
                enabled: !view.sweeping
                opacity: enabled ? 1 : 0.65
                spacing: 22
                ColumnLayout {
                    Layout.fillWidth: false
                    Layout.preferredWidth: 145
                    Action {
                        objectName: "sweepElevation"
                        Layout.fillWidth: true
                        highlight: angleDialog.tilt
                        text: qsTr("Elevation")
                        onClicked: {
                            angleDialog.axis = FlowView.Elevation
                            sweepFirst.value = Math.max(-90, Math.min(90, sweepFirst.value))
                            sweepLast.value = Math.max(-90, Math.min(90, sweepLast.value))
                            sweepStep.value = Math.min(180, sweepStep.value)
                        }
                    }
                    Action {
                        objectName: "sweepAzimuth"
                        Layout.fillWidth: true
                        highlight: !angleDialog.tilt
                        text: qsTr("Azimuth")
                        onClicked: angleDialog.axis = FlowView.Azimuth
                    }
                }
                Parameter {
                    id: sweepFirst
                    objectName: "sweepFirst"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 220
                    title: qsTr("Start")
                    suffix: "°"
                    minimum: -angleDialog.limit
                    maximum: angleDialog.limit
                    value: -10
                }
                Parameter {
                    id: sweepLast
                    objectName: "sweepLast"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 220
                    title: qsTr("End")
                    suffix: "°"
                    minimum: -angleDialog.limit
                    maximum: angleDialog.limit
                    value: 20
                }
                Parameter {
                    id: sweepStep
                    objectName: "sweepStep"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 220
                    title: qsTr("Step")
                    suffix: "°"
                    minimum: 1
                    maximum: 2 * angleDialog.limit
                    value: 2
                }
            }
            AngleReport {
                id: angleReport
                objectName: "angleReport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                rows: angleDialog.matches ? angleDialog.study.rows : []
                numberLocale: root.locale
                elevation: angleDialog.tilt
                first: sweepFirst.value
                step: sweepStep.value
                count: angleDialog.count
                running: view.sweeping
                progress: view.angleProgress
            }
            FlowError {
                Layout.fillWidth: true
                visible: !!code
                code: !angleDialog.count ? "InvalidAngleSweep" : angleDialog.matches ? view.angleError : ""
                wrapMode: Text.Wrap
                color: "#fac674"
            }
            RowLayout {
                Layout.fillWidth: true
                Action {
                    objectName: "saveAngleStudy"
                    text: qsTr("Export CSV")
                    enabled: !view.sweeping && angleDialog.completed > 0
                    opacity: enabled ? 1 : 0.48
                    onClicked: angleFile.open()
                }
                Label {
                    Layout.leftMargin: 8
                    color: "#7fe6d9"
                    text: qsTr("%1 of %2 complete").arg(angleDialog.completed).arg(angleDialog.count)
                }
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "closeAngleStudy"
                    text: qsTr("Close")
                    onClicked: angleDialog.close()
                }
                Action {
                    objectName: "runAngleStudy"
                    filled: true
                    enabled: angleDialog.count > 0
                    opacity: enabled ? 1 : 0.48
                    text: view.sweeping ? qsTr("Stop sweep")
                        : angleDialog.completed === 0 ? qsTr("Run sweep")
                        : angleDialog.completed < angleDialog.count ? qsTr("Resume") : qsTr("Run again")
                    onClicked: {
                        if (view.sweeping) view.cancelAngleStudy()
                        else view.startAngleStudy(angleDialog.axis, sweepFirst.value, sweepLast.value,
                                                  sweepStep.value, angleDialog.area)
                    }
                }
            }
        }
    }

    Dialog {
        id: validationDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(982, root.width - 40)
        height: Math.min(666, root.height - 32)
        padding: 22
        closePolicy: Popup.CloseOnEscape
        onClosed: view.cancelValidation()
        background: Rectangle { radius: 13; color: "#182535"; border.color: "#3f5166" }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                Label {
                    objectName: "validationTitle"
                    text: qsTr("Model validation · Sphere drag")
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    color: "#edf6ff"
                }
                Item { Layout.fillWidth: true }
                Label {
                    color: "#7fe6d9"
                    text: qsTr("%1 of %2 complete").arg(validationTable.completed).arg(validationTable.rows.length)
                }
            }
            ValidationTable {
                id: validationTable
                objectName: "validationTable"
                Layout.fillWidth: true
                Layout.fillHeight: true
                rows: view.validationRows
                running: view.validating
                progress: view.validationProgress
                tolerance: view.validationTolerance
                numberLocale: root.locale
            }
            FlowError {
                Layout.fillWidth: true
                visible: !!view.validationError
                code: view.validationError
                wrapMode: Text.Wrap
                color: "#fac674"
            }
            RowLayout {
                Layout.fillWidth: true
                Action {
                    objectName: "saveValidation"
                    text: qsTr("Export CSV")
                    enabled: !view.validating && validationTable.completed > 0
                    opacity: enabled ? 1 : 0.48
                    onClicked: validationFile.open()
                }
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "closeValidation"
                    text: qsTr("Close")
                    onClicked: validationDialog.close()
                }
                Action {
                    objectName: "runValidation"
                    filled: true
                    text: view.validating ? qsTr("Stop validation")
                        : validationTable.completed === 0 ? qsTr("Run validation")
                        : validationTable.completed < validationTable.rows.length ? qsTr("Resume") : qsTr("Run again")
                    onClicked: {
                        if (view.validating) view.cancelValidation()
                        else view.startValidation()
                    }
                }
            }
        }
    }

    Dialog {
        id: gridDialog
        anchors.centerIn: parent
        modal: true
        width: Math.min(960, root.width - 48)
        height: report.visible ? Math.min(640, root.height - 40) : 322
        padding: 22
        closePolicy: Popup.CloseOnEscape
        onClosed: view.cancelGridStudy()
        background: Rectangle { radius: 13; color: "#182535"; border.color: "#3f5166" }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Label {
                    objectName: "gridStudyTitle"
                    text: qsTr("Grid sensitivity")
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    color: "#edf6ff"
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideMiddle
                    text: root.modelName + "   ·   " + root.format(speed.value, 1) + " " + qsTr("m/s")
                        + (refinement.checked ? "   ·   " + qsTr("Local refinement ×2") : "")
                    color: "#b9cbdf"
                    textFormat: Text.PlainText
                }
            }
            GridReport {
                id: report
                objectName: "gridReport"
                visible: !!study.rows
                Layout.fillWidth: true
                Layout.fillHeight: true
                study: view.gridStudy
                numberLocale: root.locale
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !report.visible
                spacing: 12
                Item { Layout.fillHeight: true }
                RowLayout {
                    spacing: 10
                    Repeater {
                        model: root.resolutions
                        Rectangle {
                            id: gridCard
                            required property int modelData
                            readonly property bool cached: modelData === root.resolutions[root.quality]
                            readonly property bool current: modelData === view.studyResolution
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            implicitHeight: 55
                            radius: 7
                            color: current ? "#194547" : "#101c2a"
                            border.color: current ? "#56dfcb" : "#304055"
                            Label {
                                anchors.centerIn: parent
                                color: gridCard.current ? "#77ebda" : "#c2d0e0"
                                text: "N = " + gridCard.modelData + "   ·   " +
                                    (gridCard.cached ? qsTr("Current result")
                                    : gridCard.current ? (view.studyError ? qsTr("Error") : qsTr("Running %1%").arg(view.studyProgress))
                                    : gridCard.modelData < view.studyResolution ? qsTr("Ready") : qsTr("Waiting"))
                            }
                        }
                    }
                }
                ProgressBar {
                    id: gridProgress
                    Layout.fillWidth: true
                    visible: view.studying
                    value: view.studyProgress / 100
                    background: Rectangle { implicitHeight: 5; radius: 3; color: "#31445c" }
                    contentItem: Item {
                        Rectangle { width: parent.width * gridProgress.position; height: parent.height; radius: 3; color: "#56dfcb" }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: view.studying
                    wrapMode: Text.Wrap
                    color: "#b9cbdf"
                    text: qsTr("Progress is shown for the active grid. Cancelling leaves the original simulation and force history intact.")
                }
                FlowError {
                    Layout.fillWidth: true
                    visible: !!view.studyError
                    code: view.studyError
                    wrapMode: Text.Wrap
                    color: "#fac674"
                }
                Item { Layout.fillHeight: true }
            }
            RowLayout {
                Layout.fillWidth: true
                Action {
                    objectName: "saveGridStudy"
                    visible: report.visible
                    enabled: report.visible
                    text: qsTr("Export CSV")
                    onClicked: gridFile.open()
                }
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "closeGridStudy"
                    text: view.studying ? qsTr("Cancel comparison") : qsTr("Close")
                    filled: true
                    onClicked: gridDialog.close()
                }
            }
        }
    }

    Dialog {
        id: historyPlot
        anchors.centerIn: parent
        modal: true
        width: Math.min(920, root.width - 64)
        height: Math.min(620, root.height - 64)
        padding: 24
        background: Rectangle { radius: 13; color: "#182535"; border.color: "#3f5166" }
        contentItem: ColumnLayout {
            spacing: 16
            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTr("Force history")
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    color: "#edf6ff"
                }
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "fullRun"
                    text: qsTr("Full run")
                    highlight: !chart.averageOnly
                    onClicked: chart.averageOnly = false
                }
                Action {
                    objectName: "averagingWindow"
                    text: qsTr("Averaging window")
                    highlight: chart.averageOnly
                    onClicked: chart.averageOnly = true
                }
            }
            ForceChart {
                id: chart
                objectName: "forceChart"
                Layout.fillWidth: true
                Layout.fillHeight: true
                numberLocale: root.locale
                series: historyPlot.visible && historyButton.enabled ? view.forceSeries() : null
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 7
                Label {
                    objectName: "timeDiagnostics"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: "#b9cbdf"
                    font.pixelSize: 13
                    text: qsTr("Value / limit   ·   3 windows of %1 steps   ·   Coefficients use projected area   ·   %2 of %3 steps")
                        .arg(root.format(root.numbers.windowSteps, 0)).arg(root.format(root.numbers.steps, 0))
                        .arg(root.format(root.numbers.stepLimit, 0))
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    TimeMetric {
                        title: qsTr("Mean shift")
                        value: root.numbers.meanChange
                        limit: root.numbers.coefficientTolerance
                    }
                    TimeMetric {
                        title: qsTr("Change in σ")
                        value: root.numbers.deviationChange
                        limit: root.numbers.coefficientTolerance
                    }
                    TimeMetric {
                        title: qsTr("Peak σ")
                        value: root.numbers.peakDeviation
                        limit: root.numbers.coefficientTolerance
                    }
                    TimeMetric {
                        title: qsTr("RMS velocity change")
                        value: root.numbers.velocityChange
                        limit: root.numbers.velocityTolerance
                        percent: true
                    }
                    TimeMetric {
                        title: qsTr("Mass flow mismatch")
                        value: root.numbers.fluxImbalance
                        limit: root.numbers.fluxTolerance
                        percent: true
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: root.numbers.dragDriftWarning ? "#fac674" : "#b9cbdf"
                    text: qsTr("Mean drag  ·  first half %1 N  →  second half %2 N")
                        .arg(root.format(root.numbers.firstDragMean, 3))
                        .arg(root.format(root.numbers.secondDragMean, 3))
                }
                Action {
                    objectName: "closeForceChart"
                    text: qsTr("Close")
                    filled: true
                    onClicked: historyPlot.close()
                }
            }
        }
    }

    Dialog {
        id: info
        anchors.centerIn: parent
        modal: true
        width: Math.min(545, root.width - 40)
        padding: 24
        background: Rectangle { radius: 13; color: "#182535"; border.color: "#3f5166" }
        contentItem: ColumnLayout {
            spacing: 15
            Label { text: qsTr("How the simulation works"); color: "#edf6ff"; font.pixelSize: 21; font.bold: true }
            Repeater {
                model: [
                    qsTr("At zero angles, air flows along +X. Azimuth rotates the flow toward +Y and elevation tilts it toward +Z. Rotating the camera does not affect the simulation."),
                    qsTr("For STL files, enter the largest dimension in millimeters. The model must be closed. Walls and gaps smaller than a grid cell may disappear."),
                    qsTr("The D3Q19 solver averages forces over the last two windows. Each window lasts about L/U. Auto compares three windows and checks velocity and mass flow. See Force history for details."),
                    qsTr("At zero angles, drag acts along +X, side force along +Y and lift along +Z. These axes rotate with the flow. σ measures drag fluctuations."),
                    qsTr("Cd, Cl and Cy use the projected area by default. Enter a fixed reference area to compare angles. L/D is the signed ratio of mean lift to mean drag."),
                    qsTr("Highlights follow the local airflow at a scaled speed. Vorticity also shows strong shear. Pressure shows the final static pressure relative to the inlet. Blue means lower pressure and red means higher pressure."),
                    qsTr("Cₚ = (p − p∞) / (½ρU²), where U is the inlet speed. Colors span −1 to +1. The range under the model name includes all values. Cₚ is undefined at zero speed."),
                    qsTr("These results are preliminary. Compare several grid resolutions. The model has not been validated for engineering use and ignores air compressibility.")
                ]
                Label {
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    wrapMode: Text.Wrap
                    color: "#c3d1e2"
                    font.pixelSize: 14
                }
            }
            Action { Layout.alignment: Qt.AlignRight; text: qsTr("Got it"); filled: true; onClicked: info.close() }
        }
    }
}
