import "../styles"
import "../dialogs"
import "passfields.js" as PassFields
import Lomiri.Components 1.3
import Lomiri.Components.Popups 1.3
import QtQuick 2.4
import Utils 1.0

Item {
    id: copyText

    property string text
    property string displayText: text
    property string copyValue: text
    property string placeholderText
    property bool revealed: false
    property string otpError
    property bool commonBorder: true
    property int lBorderwidth: 0
    property int rBorderwidth: 0
    property int tBorderwidth: 0
    property int bBorderwidth: 0
    property int commonBorderWidth: 0
    property string borderColor: LomiriColors.warmGrey

    width: parent.width
    height: units.gu(6)

    Component {
        id: otpErrorDialog
        ErrorDialog {
            textError: i18n.tr("Could not generate the one-time password.")
            textErrorDescription: copyText.otpError
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.palette.normal.background

        Text {
            text: copyText.placeholderText !== "" && !copyText.revealed ? copyText.placeholderText : copyText.displayText
            anchors.left: parent.left
            anchors.leftMargin: units.gu(2)
            anchors.verticalCenter: parent.verticalCenter
            color: theme.palette.normal.backgroundText
        }

        Icon {
            id: copyIcon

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
                var isTotp = Utils.isTotp(copyText.text);
                var result = isTotp ? Utils.totp(copyText.text) : null;
                var value = PassFields.clipboardValue(isTotp, isTotp ? result.code : "", copyText.copyValue);
                if (value === null) {
                    copyText.otpError = result.error;
                    PopupUtils.open(otpErrorDialog, copyText);
                    return;
                }
                var mimeData = Clipboard.newData();
                mimeData.text = value;
                Clipboard.push(mimeData);
            }
            onReleased: {
                parent.color = theme.palette.normal.background;
            }
        }

        Icon {
            id: eyeIcon

            anchors.right: copyIcon.left
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: units.gu(2)
            height: units.gu(4)
            visible: copyText.placeholderText !== ""
            name: copyText.revealed ? "view-off" : "view-on"
            color: LomiriColors.orange
        }

        MouseArea {
            anchors.fill: eyeIcon
            anchors.margins: -units.gu(1)
            visible: eyeIcon.visible
            onClicked: copyText.revealed = !copyText.revealed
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
