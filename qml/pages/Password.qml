import "../components/passfields.js" as PassFields
import Lomiri.Components 1.3
import Lomiri.Components.Popups 1.3
import QtQuick 2.4
import Utils 1.0
import "headers"

Page {
    id: passwordPage

    property string title
    property string plainText
    property var objects

    Component.onCompleted: {
        var text_split = passwordPage.plainText.split('\n');
        var component = Qt.createComponent("../components/CopyText.qml");
        for (var i = 0; i < text_split.length; i++) {
            if (text_split[i]) {
                var object = component.createObject(container);
                object.text = text_split[i];
                object.copyValue = PassFields.copyValue(text_split[i], i);
                if (Utils.isTotp(text_split[i])) {
                    // Do not show the TOTP secret on screen
                    var name = Utils.totpName(text_split[i]);
                    object.displayText = name ? i18n.tr("One-time password (%1)").arg(name) : i18n.tr("One-time password");
                }
            }
        }
    }

    Rectangle {
        anchors.top: passwordPageHeader.bottom
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.left: parent.left
        color: theme.palette.normal.background

        Flow {
            id: container

            anchors.fill: parent
        }

    }

    header: PageHeader {
        id: passwordPageHeader

        width: parent.width
        height: units.gu(6)
        title: passwordPage.title
        leadingActionBar.height: units.gu(4)
        leadingActionBar.actions: [
            Action {
                id: backAction

                iconName: "back"
                text: "Back"
                onTriggered: {
                    passwordPage.plainText = null;
                    for (var object in objects) {
                        object.text = null;
                        object.destroy();
                    }
                    pageStack.pop();
                }
            }
        ]

        contents: Item {
            height: parent.height
            width: parent.width

            Label {
                id: labelTitle

                text: passwordPage.title
                anchors.verticalCenter: parent.verticalCenter
            }

        }

    }

}
