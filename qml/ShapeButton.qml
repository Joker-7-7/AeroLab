import QtQuick
import QtQuick.Controls.Basic
import AeroLab 1.0

AbstractButton {
    id: button
    required property int shape
    required property bool selected
    implicitHeight: 73
    implicitWidth: 66
    Accessible.name: text
    hoverEnabled: true

    background: Rectangle {
        color: button.selected ? "#133c3e" : button.hovered ? "#243449" : "#192535"
        border.width: 1
        border.color: button.selected ? "#4ddac8" : "#2b3a4d"
        radius: 9
    }
    contentItem: Column {
        spacing: 4
        topPadding: 6
        Canvas {
            id: icon
            anchors.horizontalCenter: parent.horizontalCenter
            width: 36
            height: 35
            property color ink: button.selected ? "#69e5d2" : "#bdcddd"
            onInkChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                c.strokeStyle = ink
                c.lineWidth = 1.45
                c.lineCap = "round"
                c.lineJoin = "round"
                c.beginPath()
                if (button.shape === FlowView.Sphere) {
                    c.arc(18, 17, 12, 0, Math.PI * 2)
                    c.stroke()
                    c.beginPath()
                    c.ellipse(6, 12.5, 24, 9)
                    c.ellipse(12, 5, 12, 24)
                } else if (button.shape === FlowView.Cube || button.shape === FlowView.Box) {
                    const cube = button.shape === FlowView.Cube
                    const w = cube ? 11 : 15
                    const h = cube ? 13 : 10
                    const s = cube ? 0 : 5
                    c.moveTo(18-w, 11)
                    c.lineTo(18-s, 5)
                    c.lineTo(18+w, 11)
                    c.lineTo(18+w, 11+h)
                    c.lineTo(18+s, 17+h)
                    c.lineTo(18-w, 11+h)
                    c.closePath()
                    c.moveTo(18-w, 11)
                    c.lineTo(18+s, 17)
                    c.lineTo(18+w, 11)
                    c.moveTo(18+s, 17)
                    c.lineTo(18+s, 17+h)
                } else {
                    c.moveTo(18, 22)
                    c.lineTo(18, 6)
                    c.moveTo(11, 13)
                    c.lineTo(18, 6)
                    c.lineTo(25, 13)
                    c.moveTo(7, 21)
                    c.lineTo(7, 28)
                    c.lineTo(29, 28)
                    c.lineTo(29, 21)
                }
                c.stroke()
            }
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: button.text
            color: button.selected ? "#77ebda" : "#c2cfde"
            font.pixelSize: 12
            font.weight: button.selected ? Font.DemiBold : Font.Normal
        }
    }
}
