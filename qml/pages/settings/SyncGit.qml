import "../../dialogs"
import "../headers"
import Git 1.0
import Lomiri.Components 1.3
import Lomiri.Components.Popups 1.3
import Pass 1.0
import QtQuick 2.4

Page {
    id: syncPage
    property string errorMessage
    property bool syncing: false

    Connections {
        target: Git
        onPullSucceed: {
            syncPage.syncing = false;
            PopupUtils.open(successDialog, syncPage);
        }
        onPullFailed: {
            syncPage.syncing = false;
            syncPage.errorMessage = msg;
            PopupUtils.open(errorDialog, syncPage);
        }
    }

    Column {
        anchors.top: syncHeader.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: units.gu(2)
        spacing: units.gu(1)

        TextField {
            id: passphrase
            width: parent.width
            echoMode: TextInput.Password
            placeholderText: i18n.tr('SSH key passphrase (if any)')
        }
        Button {
            width: parent.width
            enabled: !syncPage.syncing
            text: i18n.tr('Synchronize')
            onClicked: {
                syncPage.syncing = true;
                if (!Git.pullSshKey(Pass.password_store, passphrase.text)) {
                    syncPage.syncing = false;
                    syncPage.errorMessage = i18n.tr('Another Git operation is running.');
                    PopupUtils.open(errorDialog, syncPage);
                }
                passphrase.text = "";
            }
        }
    }

    Component {
        id: successDialog
        SuccessDialog {
            textSuccess: i18n.tr('Password store synchronized')
            onDialogClosed: {
                pageStack.clear();
                pageStack.push(Qt.resolvedUrl('../PasswordList.qml'));
            }
        }
    }
    Component {
        id: errorDialog
        ErrorDialog {
            textError: i18n.tr('Synchronization failed')
            textErrorDescription: syncPage.errorMessage
        }
    }
    header: StackHeader {
        id: syncHeader
        title: i18n.tr('Synchronize Password Store')
    }
}