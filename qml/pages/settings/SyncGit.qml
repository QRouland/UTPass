import "../../dialogs"
import "../../settings"
import "../headers"
import Git 1.0
import Lomiri.Components 1.3
import Lomiri.Components.Popups 1.3
import Pass 1.0
import QtQuick 2.4

Page {
    id: syncPage

    // Same values as the clone modes in ImportGitClone.qml
    property int __gitModeHTTP: 0
    property int __gitModeHTTP_AUTH: 1
    property int __gitModeSSH_KEY: 2
    property string errorMessage
    property bool syncing: false

    function __startPull() {
        switch (GitSettings.type) {
        case __gitModeHTTP_AUTH:
            return Git.pullHttpPass(Pass.password_store, secret.text);
        case __gitModeSSH_KEY:
            return Git.pullSshKey(Pass.password_store, secret.text);
        default:
            return Git.pullHttp(Pass.password_store);
        }
    }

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
            id: secret

            width: parent.width
            visible: GitSettings.type === __gitModeHTTP_AUTH || GitSettings.type === __gitModeSSH_KEY
            echoMode: TextInput.Password
            placeholderText: GitSettings.type === __gitModeSSH_KEY ? i18n.tr('SSH key passphrase (if any)') : i18n.tr('Password')
        }

        Button {
            width: parent.width
            enabled: !syncPage.syncing
            text: i18n.tr('Synchronize')
            onClicked: {
                syncPage.syncing = true;
                if (!syncPage.__startPull()) {
                    syncPage.syncing = false;
                    syncPage.errorMessage = i18n.tr('Another Git operation is running.');
                    PopupUtils.open(errorDialog, syncPage);
                }
                secret.text = "";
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
