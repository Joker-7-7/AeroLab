pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: chart
    required property var series
    required property var numberLocale
    property bool averageOnly: false
    readonly property int first: series && averageOnly ? series.averageStart : 0
    readonly property int last: series ? series.time.length - 1 : -1
    readonly property int sample: {
        if (!cursor.containsMouse || cursor.width <= 0) return last
        const fraction = Math.max(0, Math.min(1, cursor.mouseX / cursor.width))
        return first + Math.round((last - first) * fraction)
    }
    readonly property var curves: [drag, lift, side].filter(key => key.checked)
    spacing: 12

    function number(value) {
        return value.toLocaleString(numberLocale, "g", 5)
    }

    function readSample(field) {
        const values = series && series[field]
        if (!values || sample < 0 || sample >= values.length) return "—"
        return number(values[sample])
    }

    component CurveKey: AbstractButton {
        id: key
        required property string field
        required property color tint
        Accessible.name: key.text
        checkable: true
        checked: true
        enabled: !checked || chart.curves.length > 1
        hoverEnabled: true
        opacity: checked || hovered ? 1 : 0.55
        padding: 9
        background: Rectangle {
            radius: 6
            color: key.checked ? "#101d2c" : "#182535"
            border.color: key.hovered ? key.tint : "#34465b"
        }
        contentItem: RowLayout {
            spacing: 8
            Rectangle {
                implicitWidth: 10
                implicitHeight: 10
                radius: 5
                color: key.checked ? key.tint : "transparent"
                border.color: key.tint
            }
            Label { text: key.text; color: "#c5d5e6"; font.pixelSize: 13 }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: key.checked ? chart.readSample(key.field) + " " + qsTr("N") : "—"
                color: key.tint
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        CurveKey {
            id: drag
            objectName: "plotDrag"
            field: "drag"
            text: qsTr("Drag")
            tint: "#ff8277"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
        }
        CurveKey {
            id: lift
            objectName: "plotLift"
            field: "lift"
            text: qsTr("Lift")
            tint: "#6de8a2"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
        }
        CurveKey {
            id: side
            objectName: "plotSide"
            field: "side"
            text: qsTr("Side force")
            tint: "#70afff"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
        }
        Label {
            Layout.preferredWidth: 138
            horizontalAlignment: Text.AlignRight
            color: "#c5d5e6"
            font.pixelSize: 13
            text: qsTr("t = %1 s").arg(chart.readSample("time"))
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        color: "#101b29"
        radius: 8
        Canvas {
            id: plot
            objectName: "forcePlot"
            anchors.fill: parent
            readonly property int plotLeft: 90
            readonly property int plotTop: 36
            readonly property real plotWidth: width - plotLeft - 46
            readonly property real plotHeight: height - plotTop - 48
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const data = chart.series
                const first = chart.first, last = chart.last
                if (!data || last <= first || plotWidth <= 0 || plotHeight <= 0) return

                const left = plotLeft, top = plotTop
                const time = data.time
                const start = time[first], duration = time[last] - start
                const x = t => left + plotWidth * (t - start) / duration
                let low = Infinity, high = -Infinity
                for (const key of chart.curves) {
                    const values = data[key.field]
                    for (let i = first; i <= last; ++i) {
                        low = Math.min(low, values[i])
                        high = Math.max(high, values[i])
                    }
                }
                // Keep a finite scale even for a flat line, including a zero transverse force.
                const padding = (high - low) * 0.08 || Math.abs(high) * 0.1 || 1
                low -= padding
                high += padding
                const y = force => top + plotHeight * (high - force) / (high - low)
                const right = left + plotWidth, bottom = top + plotHeight
                const windowX = x(time[data.averageStart])
                c.font = "12px 'Segoe UI'"
                c.fillStyle = "#123138"
                c.fillRect(windowX, top, right - windowX, plotHeight)
                c.fillStyle = "#7de0ce"
                c.textAlign = "right"
                c.fillText(qsTr("Averaging window"), right, top - 12)
                c.fillStyle = "#a9bdd5"
                c.textAlign = "left"
                c.fillText(qsTr("Force, N"), left, top - 12)
                c.textAlign = "center"
                c.fillText(qsTr("Time, s"), left + plotWidth / 2, height - 8)
                c.strokeStyle = "#304358"
                c.beginPath()
                for (let i = 0; i <= 4; ++i) {
                    const yy = top + i * plotHeight / 4
                    const xx = left + i * plotWidth / 4
                    c.moveTo(left, yy)
                    c.lineTo(right, yy)
                    c.moveTo(xx, top)
                    c.lineTo(xx, bottom)
                    c.textAlign = "right"
                    c.fillText(chart.number(high - (high - low) * i / 4), left - 10, yy + 4)
                    c.textAlign = "center"
                    c.fillText(chart.number(start + duration * i / 4), xx, bottom + 19)
                }
                c.stroke()
                c.strokeStyle = "#598c92"
                c.beginPath()
                c.moveTo(windowX, top)
                c.lineTo(windowX, bottom)
                if (low < 0 && high > 0) {
                    c.moveTo(left, y(0))
                    c.lineTo(right, y(0))
                }
                c.stroke()
                c.lineWidth = 1.7
                c.lineJoin = "round"
                for (const key of chart.curves) {
                    const values = data[key.field]
                    c.strokeStyle = key.tint
                    c.beginPath()
                    c.moveTo(left, y(values[first]))
                    for (let i = first + 1; i <= last; ++i)
                        c.lineTo(x(time[i]), y(values[i]))
                    c.stroke()
                }
            }
        }
        MouseArea {
            id: cursor
            objectName: "plotCursor"
            x: plot.plotLeft
            y: plot.plotTop
            width: plot.plotWidth
            height: plot.plotHeight
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
            cursorShape: Qt.CrossCursor
            Rectangle {
                visible: cursor.containsMouse
                x: cursor.mouseX
                width: 1
                height: parent.height
                color: "#b3dfe9f3"
            }
        }
    }
    onSeriesChanged: plot.requestPaint()
    onAverageOnlyChanged: plot.requestPaint()
    onCurvesChanged: plot.requestPaint()
    onNumberLocaleChanged: plot.requestPaint()
}
