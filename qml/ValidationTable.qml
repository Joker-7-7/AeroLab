pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: table
    required property var rows
    required property bool running
    required property int progress
    required property real tolerance
    required property var numberLocale
    readonly property int completed: rows.filter(row => row.cd !== undefined).length
    readonly property int steady: rows.filter(row => row.steady).length
    readonly property int matched: rows.filter(row => row.steady && row.withinBand).length
    spacing: 9

    function number(value, digits) {
        return value.toLocaleString(numberLocale, "f", digits)
    }

    component Note: Label {
        color: "#b9cbdf"
        font.pixelSize: 13
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    component Cell: Label {
        color: "#e5eef7"
        font.pixelSize: 13
        horizontalAlignment: Text.AlignHCenter
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        elide: Text.ElideRight
    }

    Note {
        text: qsTr("These cases use a separate sphere at 0.1 m/s. The series can take several minutes. Stop or close to keep completed rows and resume later.")
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Layout.rightMargin: 8
        Cell { text: qsTr("Reference"); Layout.preferredWidth: 1.65 }
        Cell { text: "Re" }
        Cell { text: "N"; Layout.preferredWidth: 0.6 }
        Cell { text: qsTr("Domain, D"); Layout.preferredWidth: 1.3 }
        Cell { text: "tU/D" }
        Cell { text: qsTr("Ref. Cd") }
        Cell { text: qsTr("Solver Cd") }
        Cell { text: qsTr("Deviation"); Layout.preferredWidth: 1.2 }
        Cell { text: qsTr("Assessment"); Layout.preferredWidth: 1.8 }
    }
    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 3
        Repeater {
            model: table.rows
            Rectangle {
                id: line
                required property int index
                required property var modelData
                readonly property bool done: modelData.cd !== undefined
                readonly property bool active: table.running && index === table.completed
                readonly property color tint: !done ? "#b9cbdf" : !modelData.steady ? "#fac674"
                                              : modelData.withinBand ? "#68e5d6" : "#ff9187"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 1
                radius: 5
                color: active ? "#194547" : index % 2 === 0 ? "#101c2a" : "#142131"
                Rectangle {
                    visible: line.active
                    anchors.bottom: parent.bottom
                    width: parent.width * table.progress / 100
                    height: 2
                    color: "#56dfcb"
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    Cell {
                        Layout.preferredWidth: 1.65
                        text: line.modelData.measured ? qsTr("Experiment") : qsTr("Correlation")
                        color: line.modelData.measured ? "#7edccc" : "#9abdfb"
                    }
                    Cell { text: table.number(line.modelData.re, Number.isInteger(line.modelData.re) ? 0 : 1) }
                    Cell { text: line.modelData.resolution; Layout.preferredWidth: 0.6 }
                    Cell {
                        Layout.preferredWidth: 1.3
                        text: line.modelData.length + " × " + line.modelData.width + " × " + line.modelData.width
                    }
                    Cell { text: line.done ? table.number(line.modelData.time, 2) : "≈ " + line.modelData.duration }
                    Cell { text: table.number(line.modelData.reference, 4) }
                    Cell {
                        objectName: "validationCd" + line.index
                        text: line.done ? table.number(line.modelData.cd, 4) : "—"
                        font.weight: Font.DemiBold
                    }
                    Cell {
                        color: line.tint
                        Layout.preferredWidth: 1.2
                        text: line.done ? (line.modelData.deviation > 0 ? "+" : "")
                            + table.number(100 * line.modelData.deviation, 2) + "%" : "—"
                    }
                    Cell {
                        color: line.tint
                        Layout.preferredWidth: 1.8
                        text: line.active ? qsTr("Running %1%").arg(table.progress)
                            : !line.done ? "—"
                            : line.modelData.fluxWarning !== undefined
                                ? qsTr("Flow mismatch %1%").arg(table.number(100 * line.modelData.fluxWarning, 2))
                            : line.modelData.velocityWarning !== undefined
                                ? qsTr("RMS Δu/U %1%").arg(table.number(100 * line.modelData.velocityWarning, 2))
                            : !line.modelData.steady ? qsTr("Steadiness unconfirmed")
                            : line.modelData.withinBand ? qsTr("Within band") : qsTr("Outside band")
                    }
                }
            }
        }
    }
    Note {
        color: "#e5eef7"
        text: qsTr("%2 of %3 runs meet the steady flow criteria and fall within ±%1% of the reference. Steady flow remains unconfirmed in %4.")
            .arg(table.number(100 * table.tolerance, 0)).arg(table.matched)
            .arg(table.completed).arg(table.completed - table.steady)
    }
    Note {
        text: qsTr("D is sphere diameter, N is cells per diameter. Measurements come from Roos and Willmarth (1971), table 1. Re = 100 uses the Schiller–Naumann correlation. The band is a project screening threshold.")
    }
}
