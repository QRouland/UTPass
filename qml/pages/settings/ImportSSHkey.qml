import "../../components"
import "../../dialogs"
import Git 1.0
import Lomiri.Components 1.3
import Lomiri.Components.Popups 1.3
import Lomiri.Content 1.3
import QtQuick 2.4
import Utils 1.0

ImportFile {
    id: importSSHKeyPage

    property bool isPrivateKey
    property bool isKnownHosts: false

    headerTitle: isKnownHosts ? i18n.tr("Trusted SSH Hosts Import") : i18n.tr("SSH Key Import")
    dialogSuccessTxt: isKnownHosts ? i18n.tr("Trusted SSH hosts imported") : i18n.tr("SSH Key successfully imported !")
    dialogErrorTxt: isKnownHosts ? i18n.tr("Trusted SSH hosts import failed") : i18n.tr("SSH Key import failed !")
    contentPicker.onPeerSelected: {
        {
            importSSHKeyPage.contentPicker.peer.selectionType = ContentTransfer.Single;
            importSSHKeyPage.activeTransfer = importSSHKeyPage.contentPicker.peer.request();
            importSSHKeyPage.activeTransfer.stateChanged.connect(function() {
                if (importSSHKeyPage.activeTransfer.state === ContentTransfer.Charged) {
                    console.log("Charged");
                    console.log(importSSHKeyPage.activeTransfer.items[0].url);
                    var ret = isKnownHosts ? Git.importKnownHosts(importSSHKeyPage.activeTransfer.items[0].url)
                                           : Git.importSshKey(importSSHKeyPage.activeTransfer.items[0].url, isPrivateKey);
                    Utils.rmFile(importSSHKeyPage.activeTransfer.items[0].url);
                    importSSHKeyPage.activeTransfer = null;
                    if (ret)
                        PopupUtils.open(dialogImportKeyPageSucess);
                    else
                        PopupUtils.open(dialogImportKeyPageError);
                }
            });
        };
    }

    Component {
        id: dialogImportKeyPageError
        ErrorDialog { textError: importSSHKeyPage.dialogErrorTxt }
    }

    Component {
        id: dialogImportKeyPageSucess
        SuccessDialog {
            textSuccess: importSSHKeyPage.dialogSuccessTxt
            onDialogClosed: pageStack.pop()
        }
    }
}
