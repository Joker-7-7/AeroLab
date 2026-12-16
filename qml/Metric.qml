import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: metric
    required property string title
    required property string value
    required property string detail
    property string unit: ""
    property bool primary: false
    spacing: 5
    Label {
        text: metric.title
        color: "#9bacc3"
        font.pixelSize: 13
        Layout.fillWidth: true
        elide: Text.ElideRight
    }
    RowLayout {
        spacing: 7
        Layout.fillWidth: true
        Label {
            text: metric.value
            color: metric.primary ? "#66e4d3" : "#eff5fc"
            font.pixelSize: 27
            font.weight: Font.DemiBold
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 16
            Layout.maximumWidth: metric.width - (units.visible ? units.implicitWidth + 8 : 0)
        }
        Label {
            id: units
            visible: metric.unit !== ""
            text: metric.unit
            font.pixelSize: 15
            color: "#a9bace"
            Layout.alignment: Qt.AlignBaseline
        }
        Item { Layout.fillWidth: true }
    }
    Label {
        text: metric.detail
        color: "#b1c6de"
        font.pixelSize: 14
        font.weight: Font.Medium
    }
}
