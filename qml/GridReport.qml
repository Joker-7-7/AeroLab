pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: report
    required property var study
    required property var numberLocale
    readonly property var rows: study.rows || []
    readonly property var names: [qsTr("Drag"), qsTr("Lift"), qsTr("Side force")]
    readonly property var symbols: ["Cd", "Cl", "Cy"]
    readonly property var colors: ["#ff8278", "#53e69e", "#75b5ff"]
    readonly property string warning: {
        const warnings = []
        if (rows.some(row => !row.stable)) warnings.push(qsTr("Force statistics are still changing. Run length may affect the differences."))
        if (study.nonMonotonic) {
            const changed = symbols.filter((name, i) => study.nonMonotonic[i])
            if (changed.length) warnings.push(qsTr("Non-monotonic trend in %1").arg(changed.join(", ")))
        }
        if (rows.some(row => row.geometryWarning)) warnings.push(qsTr("Under-resolved geometry"))
        if (rows.some(row => row.viscosityWarning)) warnings.push(qsTr("Viscosity rounding warning"))
        return warnings.join("   ·   ")
    }
    spacing: 10

    function number(value) {
        return value.toLocaleString(numberLocale, "g", 5)
    }
    function tint(level) {
        if (level === "high") return "#ff9187"
        if (level === "moderate") return "#fac674"
        return warning ? "#b9cbdf" : "#68e5d6"
    }

    component Note: Label {
        font.pixelSize: 13
        color: "#b9cbdf"
    }
    component Cell: Note {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        horizontalAlignment: Text.AlignHCenter
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Label {
            objectName: "gridSensitivity"
            font.weight: Font.DemiBold
            font.pixelSize: 16
            color: report.warning && report.study.sensitivity === "low" ? "#fac674" : report.tint(report.study.sensitivity)
            text: {
                if (!report.rows.length) return ""
                if (report.study.sensitivity === "high") return qsTr("High sensitivity")
                if (report.study.sensitivity === "moderate") return qsTr("Moderate sensitivity")
                return report.warning ? qsTr("Inconclusive comparison") : qsTr("Low sensitivity")
            }
        }
        Note {
            text: report.rows.length ? qsTr("Largest change from N = %1 to %2")
                .arg(report.rows[1].resolution).arg(report.rows[2].resolution) : ""
        }
        Item { Layout.fillWidth: true }
        Note {
            text: report.rows.length ? qsTr("Projected area %1 m²").arg(report.number(report.rows[0].area)) : ""
        }
    }
    Note {
        objectName: "gridWarning"
        visible: text.length > 0
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: "#fac674"
        text: report.warning
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 10
        Repeater {
            model: report.rows.length ? 3 : 0
            Rectangle {
                id: card
                required property int index
                readonly property color accent: report.colors[index]
                readonly property var values: report.rows.map(row => row.loads[index].coefficient)
                readonly property real low: Math.min(...values)
                readonly property real high: Math.max(...values)
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                radius: 8
                color: "#101c2a"
                border.color: "#304055"
                Label {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.margins: 12
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    text: report.symbols[card.index] + "   " + report.names[card.index]
                    color: card.accent
                }
                Item {
                    id: plot
                    anchors.fill: parent
                    anchors.margins: 45
                    anchors.topMargin: 62
                    anchors.bottomMargin: 36
                    function point(i) {
                        const rows = report.rows
                        if (!rows.length) return Qt.point(0, 0)
                        const fraction = (rows[i].resolution - rows[0].resolution)
                                       / (rows[2].resolution - rows[0].resolution)
                        // Keep roundoff near zero from filling the plot.
                        const level = 0.5 + ((card.high + card.low) / 2 - card.values[i])
                                    / Math.max(0.002, card.high - card.low)
                        return Qt.point(width * fraction, height * level)
                    }
                    Repeater {
                        model: 3
                        Rectangle {
                            required property int index
                            x: -24
                            y: index * plot.height / 2
                            width: plot.width + 48
                            height: 1
                            color: "#26394e"
                        }
                    }
                    Repeater {
                        model: 2
                        Rectangle {
                            required property int index
                            readonly property point a: plot.point(index)
                            readonly property point b: plot.point(index + 1)
                            x: a.x
                            y: a.y - 1
                            width: Math.hypot(b.x - a.x, b.y - a.y)
                            height: 2
                            color: card.accent
                            antialiasing: true
                            transformOrigin: Item.Left
                            rotation: Math.atan2(b.y - a.y, b.x - a.x) * 180 / Math.PI
                        }
                    }
                    Repeater {
                        model: report.rows
                        Item {
                            id: marker
                            required property int index
                            required property var modelData
                            readonly property point pos: plot.point(index)
                            x: pos.x
                            y: pos.y
                            Rectangle {
                                width: 9
                                height: 9
                                radius: 5
                                anchors.centerIn: parent
                                color: card.accent
                                border.color: "#101c2a"
                            }
                            Note {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.top
                                anchors.bottomMargin: 6
                                leftPadding: 3
                                rightPadding: 3
                                background: Rectangle { radius: 3; color: "#101c2a" }
                                text: report.number(marker.modelData.loads[card.index].coefficient)
                                color: "#edf5ff"
                            }
                            Note {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: plot.height - marker.y + 9
                                text: "N = " + marker.modelData.resolution
                            }
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Note { Layout.preferredWidth: 125; text: qsTr("Grid / steps") }
        Repeater {
            model: report.names
            Cell { required property string modelData; text: modelData }
        }
        Note { Layout.preferredWidth: 145; horizontalAlignment: Text.AlignRight; text: qsTr("Force statistics") }
    }
    Repeater {
        model: report.rows
        ColumnLayout {
            id: row
            required property var modelData
            required property int index
            Layout.fillWidth: true
            spacing: 7
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#304055" }
            RowLayout {
                Layout.fillWidth: true
                Note {
                    Layout.preferredWidth: 125
                    text: "N = " + row.modelData.resolution + "   ·   " + row.modelData.steps
                    color: "#edf5ff"
                }
                Repeater {
                    model: row.modelData.loads
                    Item {
                        id: entry
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: content.implicitHeight
                        ColumnLayout {
                            id: content
                            anchors.centerIn: parent
                            spacing: 3
                            RowLayout {
                                objectName: "gridLoad" + row.index + "_" + entry.index
                                Layout.alignment: Qt.AlignHCenter
                                spacing: 8
                                Note { text: report.number(entry.modelData.force) + " " + qsTr("N"); color: "#edf5ff" }
                                Note {
                                    visible: row.index > 0
                                    color: report.tint(entry.modelData.sensitivity)
                                    font.weight: Font.DemiBold
                                    text: entry.modelData.relative === undefined ? "—"
                                        : (100 * entry.modelData.relative).toLocaleString(report.numberLocale, "f", 2) + "%"
                                }
                            }
                            Note {
                                Layout.alignment: Qt.AlignHCenter
                                visible: row.index > 0
                                font.pixelSize: 12
                                color: entry.modelData.relative === undefined ? report.tint(entry.modelData.sensitivity) : "#b9cbdf"
                                text: row.index ? "ΔF " + report.number(entry.modelData.deltaForce) + " " + qsTr("N")
                                    + "   ΔC " + report.number(entry.modelData.deltaCoefficient) : ""
                            }
                        }
                    }
                }
                Note {
                    Layout.preferredWidth: 145
                    horizontalAlignment: Text.AlignRight
                    color: row.modelData.stable ? "#b9cbdf" : "#fac674"
                    text: row.modelData.steady ? qsTr("Steady flow")
                        : row.modelData.stable ? qsTr("Stable") : qsTr("Changing")
                }
            }
        }
    }
    Note {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: "#96aec8"
        text: qsTr("N is the base resolution. Each plot has its own scale. Changes are absolute and refer to the preceding grid. Bands are <2%, 2–5% and >5%. For |C| < 0.1, use ΔC limits of 0.002 and 0.005 instead of percentages.")
        textFormat: Text.PlainText
    }
}
