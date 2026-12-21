import "../styles"
import Lomiri.Components 1.3
import QtQuick 2.4
import Utils 1.0

Item {
    id: copyText

    property string text
    property string displayText: text
    property string copyValue: text
    property bool commonBorder: true
    property int lBorderwidth: 0
    property int rBorderwidth: 0
    property int tBorderwidth: 0
    property int bBorderwidth: 0
    property int commonBorderWidth: 0
    property string borderColor: LomiriColors.warmGrey

    width: parent.width
    height: units.gu(6)

    Rectangle {
        anchors.fill: parent
        color: theme.palette.normal.background

        Text {
            text: copyText.displayText
            anchors.left: parent.left
            anchors.leftMargin: units.gu(2)
            anchors.verticalCenter: parent.verticalCenter
            color: theme.palette.normal.backgroundText
        }

        Icon {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: units.gu(2)
            height: units.gu(4)
            name: "edit-copy"
            color: LomiriColors.orange
        }

        MouseArea {
            anchors.fill: parent
            onPressed: {
                parent.color = LomiriColors.warmGrey;
            }
            onClicked: {
                var mimeData = Clipboard.newData();
                // For an otpauth://totp line, copy the current one-time password.
                var otp = Utils.totp(copyText.text);
                mimeData.text = otp ? otp : copyText.copyValue;
                Clipboard.push(mimeData);
            }
            onReleased: {
                parent.color = theme.palette.normal.background;
            }
        }

        CustomBorder {
            id: cb

            commonBorder: copyText.commonBorder
            lBorderwidth: copyText.lBorderwidth
            rBorderwidth: copyText.rBorderwidth
            tBorderwidth: copyText.tBorderwidth
            bBorderwidth: copyText.bBorderwidth
            borderColor: copyText.borderColor
        }

    }

}
