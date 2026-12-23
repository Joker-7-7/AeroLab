import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: control
    required property string title
    required property string suffix
    required property real minimum
    required property real maximum
    required property real value
    property int decimals: 0
    readonly property string formattedValue: value.toLocaleString(slider.locale, "f", decimals)
    signal edited()
    spacing: 4

    function commit(raw) {
        const n = Number(raw.replace(",", "."))
        if (raw.trim().length && Number.isFinite(n)) {
            const updated = Number(Math.min(maximum, Math.max(minimum, n)).toFixed(decimals))
            if (updated !== value) {
                value = updated
                edited()
            }
        }
        edit.text = formattedValue
    }
    onFormattedValueChanged: if (!edit.activeFocus) edit.text = formattedValue

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: control.title
            color: "#e1e9f4"
            font.pixelSize: 14
            Layout.fillWidth: true
        }
        Rectangle {
            implicitWidth: 96
            implicitHeight: 32
            color: "#0e1723"
            radius: 6
            border.color: edit.activeFocus ? "#53dacb" : "#334152"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 7
                anchors.rightMargin: 9
                spacing: 5
                TextInput {
                    id: edit
                    objectName: "parameterInput"
                    Accessible.name: control.title
                    Layout.fillWidth: true
                    color: "#eef6ff"
                    selectionColor: "#26746f"
                    horizontalAlignment: TextInput.AlignRight
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    selectByMouse: true
                    maximumLength: 8
                    clip: true
                    // Keep the user's text intact until commit, including a partial decimal.
                    Component.onCompleted: text = control.formattedValue
                    validator: RegularExpressionValidator { regularExpression: /-?[0-9]*[.,]?[0-9]*/ }
                    onEditingFinished: control.commit(text)
                    onAccepted: focus = false
                    onActiveFocusChanged: if (activeFocus) selectAll()
                }
                Label {
                    text: control.suffix
                    color: "#97a9be"
                    font.pixelSize: 13
                }
            }
        }
    }

    Slider {
        id: slider
        objectName: "parameterSlider"
        Accessible.name: control.title
        Layout.fillWidth: true
        implicitHeight: 23
        from: control.minimum
        to: control.maximum
        stepSize: Math.pow(10, -control.decimals)
        value: control.value
        leftPadding: 0
        rightPadding: 0
        onMoved: {
            control.value = Number(value.toFixed(control.decimals))
            control.edited()
        }
        background: Rectangle {
            x: slider.leftPadding
            y: slider.height / 2 - height / 2
            width: slider.availableWidth
            height: 4
            radius: 2
            color: "#344355"
            Rectangle {
                height: parent.height
                width: slider.visualPosition * parent.width
                color: "#4ed8c7"
                radius: 2
            }
        }
        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: (slider.height - height) / 2
            width: 15
            height: 15
            radius: 8
            color: slider.pressed ? "white" : "#68e5d6"
            border.width: 2
            border.color: "#16383c"
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            color: "#8598b0"
            text: control.minimum
            font.pixelSize: 11
        }
        Item { Layout.fillWidth: true }
        Label {
            color: "#8598b0"
            text: control.maximum
            font.pixelSize: 11
        }
    }
}
