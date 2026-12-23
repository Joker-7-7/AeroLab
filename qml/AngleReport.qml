pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: report
    required property var rows
    required property var numberLocale
    required property bool elevation
    required property int first
    required property int step
    required property int count
    required property bool running
    required property int progress
    // In A/B mode both lists contain only matched directions in ascending angle order.
    property var baselineRows: []
    readonly property bool comparing: baselineRows.length > 0
    property int mode: 0
    readonly property string axis: elevation ? qsTr("Elevation") : qsTr("Azimuth")
    readonly property bool polar: mode === 3
    readonly property string field: ["cl", "cd", "liftToDrag", "cl"][mode]
    readonly property string symbol: ["Cl", "Cd", "L/D", "Cl"][mode]
    readonly property var selected: rows[table.currentIndex]
    readonly property var headings: comparing
        ? [qsTr("Angle"), "A · Cd", "B · Cd", "A · Cl", "B · Cl", "A · L/D", "B · L/D", qsTr("Flow / warnings")]
        : [qsTr("Angle"), qsTr("Drag, N"), qsTr("Lift, N"), qsTr("Side, N"),
           "Cd", "Cl", "Cy", "L/D", qsTr("Flow / warnings")]
    spacing: 8

    function number(value) {
        return value === undefined ? "—" : value.toLocaleString(numberLocale, "g", 5)
    }
    function angle(index) {
        if (comparing && rows[index]) return elevation ? rows[index].elevation : rows[index].azimuth
        return first + index * step
    }
    function warnings(row) {
        const flags = []
        if (row.geometryWarning) flags.push(qsTr("Geometry"))
        if (row.viscosityWarning) flags.push(qsTr("Viscosity"))
        if (row.driftWarning) flags.push(qsTr("Drift"))
        if (row.oscillationWarning) flags.push(qsTr("Oscillation"))
        return flags
    }
    function assessment(row) {
        const state = row.steady ? qsTr("Steady") : row.stable ? qsTr("Stable forces") : qsTr("Changing forces")
        return [state, ...warnings(row)].join(" · ")
    }
    function caution(row) {
        return !row.steady || row.geometryWarning || row.viscosityWarning || row.driftWarning || row.oscillationWarning
    }

    component Note: Label {
        color: "#b9cbdf"
        font.pixelSize: 13
    }
    RowLayout {
        Layout.fillWidth: true
        Repeater {
            model: ["Cl", "Cd", "L/D", qsTr("Polar · Cl vs Cd")]
            AbstractButton {
                id: tab
                required property int index
                required property string modelData
                objectName: "anglePlotMode" + index
                Accessible.name: modelData
                Accessible.checked: report.mode === index
                padding: 6
                horizontalPadding: 14
                hoverEnabled: true
                onClicked: report.mode = index
                contentItem: Note {
                    text: tab.modelData
                    color: report.mode === tab.index ? "#77ebda" : "#c2d0e0"
                    font.weight: Font.DemiBold
                }
                background: Rectangle {
                    radius: 6
                    color: report.mode === tab.index ? "#194547" : tab.hovered ? "#26394e" : "#192535"
                    border.color: report.mode === tab.index ? "#38766f" : "#34465b"
                }
            }
        }
        Item { Layout.fillWidth: true }
        Note { visible: report.comparing; text: "●  A"; color: "#56dfcb"; font.weight: Font.DemiBold }
        Note { visible: report.comparing; text: "●  B"; color: "#8ab9ff"; font.weight: Font.DemiBold }
        Note {
            visible: !report.comparing
            text: report.selected ? report.angle(table.currentIndex) + "°    ·    Cd "
                + report.number(report.selected.cd) + "    Cl " + report.number(report.selected.cl)
                + "    L/D " + report.number(report.selected.liftToDrag) : ""
            color: "#edf6ff"
        }
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: 230
        color: "#101b29"
        radius: 8
        Canvas {
            id: plot
            objectName: "anglePlot"
            anchors.fill: parent
            property var points: []
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                const rows = report.rows
                const left = 92, right = width - 58, top = 27, bottom = height - 43
                const field = report.field
                const all = [...report.baselineRows, ...rows]
                const values = all.map(row => row[field]).filter(value => value !== undefined)
                points = []
                if (!values.length || bottom <= top || right <= left) return

                // Keep the full angle range visible while the series is still growing.
                const range = data => {
                    const lo = Math.min(...data), hi = Math.max(...data)
                    const pad = Math.max((hi - lo) * 0.1, Math.abs(hi) * 0.001, 0.001)
                    return [lo - pad, hi + pad]
                }
                const [xmin, xmax] = report.polar ? range(all.map(row => row.cd))
                    : [report.angle(0), report.angle(report.count - 1)]
                const [ymin, ymax] = range(values)
                const x = value => left + (right - left) * (value - xmin) / (xmax - xmin)
                const y = value => bottom - (bottom - top) * (value - ymin) / (ymax - ymin)
                c.font = "12px 'Segoe UI'"
                c.fillStyle = "#b9cbdf"
                c.textAlign = "left"
                c.fillText(report.symbol, left, 17)
                c.textAlign = "center"
                c.fillText(report.polar ? "Cd" : report.axis + " (°)", (left + right) / 2, height - 6)
                c.strokeStyle = "#304358"
                c.beginPath()
                for (let i = 0; i <= 4; ++i) {
                    const vx = xmin + (xmax - xmin) * i / 4
                    const vy = ymin + (ymax - ymin) * i / 4
                    c.moveTo(left, y(vy))
                    c.lineTo(right, y(vy))
                    c.moveTo(x(vx), top)
                    c.lineTo(x(vx), bottom)
                    c.textAlign = "right"
                    c.fillText(report.number(vy), left - 10, y(vy) + 4)
                    c.textAlign = "center"
                    c.fillText(report.number(vx), x(vx), bottom + 18)
                }
                c.stroke()
                if (ymin < 0 && ymax > 0) {
                    c.strokeStyle = "#598c92"
                    c.beginPath()
                    c.moveTo(left, y(0))
                    c.lineTo(right, y(0))
                    c.stroke()
                }
                const markers = []
                function curve(data, tint) {
                    c.strokeStyle = tint
                    c.lineWidth = 2
                    c.beginPath()
                    let connected = false
                    for (let i = 0; i < data.length; ++i) {
                        const row = data[i]
                        // A missing L/D breaks the curve. Preserve angle order even on a folded polar.
                        if (row[field] === undefined) {
                            connected = false
                            continue
                        }
                        const px = x(report.polar ? row.cd : report.angle(i))
                        const py = y(row[field])
                        markers.push({ x: px, y: py, index: i, tint: tint, caution: report.caution(row) })
                        if (connected) c.lineTo(px, py)
                        else c.moveTo(px, py)
                        connected = true
                    }
                    c.stroke()
                }
                if (report.comparing) curve(report.baselineRows, "#56dfcb")
                curve(rows, report.comparing ? "#8ab9ff" : "#56dfcb")
                for (const p of markers) {
                    c.fillStyle = p.caution ? "#fac674" : p.tint
                    c.beginPath()
                    c.arc(p.x, p.y, 4, 0, 2 * Math.PI)
                    c.fill()
                    if (p.index === table.currentIndex) {
                        c.strokeStyle = "#edf6ff"
                        c.beginPath()
                        c.arc(p.x, p.y, 7, 0, 2 * Math.PI)
                        c.stroke()
                    }
                }
                points = markers
            }
            MouseArea {
                anchors.fill: parent
                onClicked: mouse => {
                    let best = Infinity
                    let index = -1
                    for (const p of plot.points) {
                        const distance = Math.hypot(p.x - mouse.x, p.y - mouse.y)
                        if (distance < best) {
                            index = p.index
                            best = distance
                        }
                    }
                    if (index >= 0) table.currentIndex = index
                }
            }
        }
        Note {
            anchors.centerIn: parent
            visible: !plot.points.length
            text: report.rows.length ? qsTr("L/D is undefined at zero drag.")
                : report.running ? qsTr("Calculating the first point…")
                : qsTr("Run the sweep to plot the selected coefficient and the drag polar.")
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Note {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: report.rows.length ? "#fac674" : "#b9cbdf"
            text: report.rows.length ? qsTr("Amber points have warnings or unconfirmed steady flow.")
                : qsTr("Stop or close to keep completed points. A new simulation clears the sweep.")
        }
        Note {
            color: "#7fe6d9"
            text: report.comparing && report.selected ? report.axis + "  " + report.angle(table.currentIndex) + "°"
                : report.running && report.rows.length < report.count
                ? qsTr("%1° · Running %2%").arg(report.angle(report.rows.length)).arg(report.progress)
                : report.selected ? qsTr("Area %1 m² · Time %2 s")
                    .arg(report.number(report.selected.area)).arg(report.number(report.selected.time)) : ""
        }
    }

    component Columns: RowLayout {
        id: columns
        required property var cells
        property bool caution: false
        spacing: 4
        Repeater {
            model: columns.cells
            Note {
                required property int index
                required property string modelData
                readonly property bool status: index === report.headings.length - 1
                Layout.fillWidth: true
                Layout.preferredWidth: status ? (report.comparing ? 3.2 : 2.7) : 1
                text: modelData
                horizontalAlignment: Text.AlignHCenter
                color: status && columns.caution ? "#fac674"
                    : report.comparing && index > 0 && !status ? (index % 2 ? "#65e6d4" : "#8ab9ff") : "#c9dbed"
                wrapMode: status ? Text.Wrap : Text.NoWrap
                elide: Text.ElideRight
            }
        }
    }
    Columns {
        Layout.fillWidth: true
        Layout.rightMargin: 14
        cells: report.headings
    }
    ListView {
        id: table
        objectName: "angleTable"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: 156
        clip: true
        spacing: 3
        model: report.count
        ScrollBar.vertical: ScrollBar {}
        onCurrentIndexChanged: plot.requestPaint()
        delegate: AbstractButton {
            id: line
            required property int index
            readonly property var point: report.rows[index]
            readonly property var pointA: report.baselineRows[index]
            readonly property bool active: report.running && index === report.rows.length
            readonly property string stateText: point && pointA
                ? "A · " + report.assessment(pointA) + "\nB · " + report.assessment(point)
                : point ? report.assessment(point)
                : active ? qsTr("Running %1%").arg(report.progress) : qsTr("Waiting")
            width: table.width - 14
            height: Math.max(32, values.implicitHeight + 8)
            enabled: !!point
            Accessible.name: values.cells.join(" ")
            onClicked: table.currentIndex = index
            background: Rectangle {
                radius: 5
                color: line.active || (line.point && line.index === table.currentIndex) ? "#194547"
                    : line.index % 2 === 0 ? "#101c2a" : "#142131"
                Rectangle {
                    visible: line.active
                    anchors.bottom: parent.bottom
                    width: parent.width * report.progress / 100
                    height: 2
                    color: "#56dfcb"
                }
            }
            contentItem: Columns {
                id: values
                caution: (!!line.point && report.caution(line.point)) || (!!line.pointA && report.caution(line.pointA))
                cells: {
                    const row = line.point
                    if (line.pointA && row) {
                        const pairs = []
                        for (const key of ["cd", "cl", "liftToDrag"])
                            pairs.push(report.number(line.pointA[key]), report.number(row[key]))
                        return [report.angle(line.index) + "°", ...pairs, line.stateText]
                    }
                    const loads = ["drag", "lift", "sideForce", "cd", "cl", "cy", "liftToDrag"]
                    return [report.angle(line.index) + "°", ...loads.map(key => row ? report.number(row[key]) : "—"),
                            line.stateText]
                }
            }
        }
    }
    onRowsChanged: {
        table.currentIndex = rows.length - 1
        plot.requestPaint()
    }
    onModeChanged: plot.requestPaint()
    onBaselineRowsChanged: plot.requestPaint()
    onNumberLocaleChanged: plot.requestPaint()
}
