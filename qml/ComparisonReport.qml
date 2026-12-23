pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: report
    required property var values
    required property var numberLocale
    required property var shapeNames
    readonly property var labels: [qsTr("Drag, N"), qsTr("Lift, N"), qsTr("Side force, N"), "Cd", "Cl", "Cy", "L/D"]
    readonly property string mismatch: {
        const differences = []
        if (values.speedMismatch) differences.push(qsTr("speed"))
        if (values.directionMismatch) differences.push(qsTr("direction"))
        if (values.gridMismatch) differences.push(qsTr("grid"))
        if (values.durationMismatch) differences.push(qsTr("run length"))
        return differences.join(", ")
    }
    spacing: 9

    function number(value, signed = false) {
        if (value === undefined) return "—"
        return (signed && value > 0 ? "+" : "") + value.toLocaleString(numberLocale, "g", 5)
    }
    function description(run) {
        const name = run.fileName || shapeNames[run.shape]
        const size = run.sizeMm.map(value => number(value)).join(" × ")
        return name + "   ·   " + size + " " + qsTr("mm")
    }
    function conditions(run) {
        const length = run.extraWindows ? qsTr("Auto ×%1").arg(1 + run.extraWindows / 6) : qsTr("Fixed")
        return [number(run.speed) + " " + qsTr("m/s"), qsTr("Azimuth %1°").arg(number(run.azimuth)),
                qsTr("Elevation %1°").arg(number(run.elevation)),
                "N = " + run.resolution + (run.refine ? " ×2" : ""), length].join("   ·   ")
    }
    function diagnostics(run) {
        const flags = [run.steady ? qsTr("Steady flow") : run.stable ? qsTr("Stable forces") : qsTr("Changing forces")]
        if (run.geometryWarning) flags.push(qsTr("Geometry"))
        if (run.viscosityWarning) flags.push(qsTr("Viscosity"))
        if (run.driftWarning) flags.push(qsTr("Drift"))
        if (run.oscillationWarning) flags.push(qsTr("Oscillation"))
        return flags.join(" · ")
    }

    component Note: Label {
        font.pixelSize: 13
        textFormat: Text.PlainText
        color: "#b9cbdf"
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    component Cell: Note {
        Layout.preferredWidth: 1
        horizontalAlignment: Text.AlignRight
        wrapMode: Text.NoWrap
    }
    component Summary: Rectangle {
        id: card
        required property string letter
        required property var run
        required property color tint
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: summary.implicitHeight + 24
        color: "#101c2a"
        border.color: "#304055"
        radius: 8
        ColumnLayout {
            id: summary
            anchors.fill: parent
            anchors.margins: 12
            spacing: 5
            Note {
                text: card.letter + "     " + report.description(card.run)
                color: card.tint
                font.weight: Font.DemiBold
                font.pixelSize: 16
                elide: Text.ElideMiddle
                wrapMode: Text.NoWrap
            }
            Note { text: report.conditions(card.run) }
            Note {
                text: qsTr("Projection %1 m²  ·  Time %2 s  ·  Sweep points %3")
                    .arg(report.number(card.run.area)).arg(report.number(card.run.time)).arg(card.run.points)
            }
            Note {
                text: report.diagnostics(card.run)
                color: card.run.steady && !card.run.geometryWarning && !card.run.viscosityWarning
                    && !card.run.driftWarning && !card.run.oscillationWarning ? "#68e5d6" : "#fac674"
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: false
        spacing: 12
        Summary { letter: "A"; run: report.values.a; tint: "#65e6d4" }
        Summary { letter: "B"; run: report.values.b; tint: "#8ab9ff" }
    }
    Note {
        objectName: "comparisonMismatch"
        visible: !!report.mismatch
        text: qsTr("To see differences, use the same %1 for both runs.").arg(report.mismatch)
        color: "#fac674"
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 12
        Layout.rightMargin: 12
        Cell { text: qsTr("Metric"); horizontalAlignment: Text.AlignLeft }
        Cell { text: "A"; color: "#65e6d4" }
        Cell { text: "B"; color: "#8ab9ff" }
        Cell { text: "B − A" }
        Cell { text: qsTr("Change, %") }
    }
    Repeater {
        model: report.values.metrics
        Rectangle {
            id: line
            required property int index
            required property var modelData
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 36
            Layout.minimumHeight: 23
            color: index % 2 === 0 ? "#101c2a" : "#142131"
            radius: 5
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                Cell {
                    text: report.labels[line.index]
                    horizontalAlignment: Text.AlignLeft
                    color: "#edf6ff"
                }
                Cell { text: report.number(line.modelData.a); color: "#65e6d4" }
                Cell { text: report.number(line.modelData.b); color: "#8ab9ff" }
                Cell {
                    objectName: "comparisonDelta" + line.index
                    text: report.number(line.modelData.delta, true)
                    color: "#edf6ff"
                }
                Cell {
                    text: line.modelData.relative === undefined ? "—"
                        : report.number(100 * line.modelData.relative, true) + "%"
                }
            }
        }
    }
    Note {
        text: qsTr("Changes use the magnitude of A. Percentages are omitted near zero. Check flow warnings before interpreting small differences.")
    }
    Note {
        objectName: "comparisonSweepHint"
        color: "#a9bdd5"
        text: {
            const v = report.values
            if (!v.a.points) return qsTr("For a polar comparison, run an angle sweep before saving A.")
            if (!v.b.points) return qsTr("Run an angle sweep for B to compare it with A.")
            if (v.a.axis !== v.b.axis) return qsTr("Choose the same sweep axis for both models.")
            if (v.speedMismatch || v.gridMismatch || v.durationMismatch)
                return qsTr("Match speed, grid and run length to overlay the sweeps.")
            if (v.aRows.length < 2) return qsTr("The sweeps need at least two common flow directions.")
            return qsTr("The overlay uses %1 common directions. Select Angle sweeps to compare the curves.").arg(v.aRows.length)
        }
    }
}
