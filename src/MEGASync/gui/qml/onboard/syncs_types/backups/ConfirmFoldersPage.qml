import QtQuick

import common
import BackupsComponent

ConfirmFoldersPageForm {
    id: root

    required property BackupsComponent backupCandidatesComponentAccessRef

    signal confirmFoldersMoveToSelect
    signal confirmFoldersMoveToFinal(bool success)
    signal createBackups()

    footerButtons {
        leftPrimary.text: Strings.skip
        leftPrimary.onClicked: {
            window.close();
        }

        rightSecondary.onClicked: {
            root.confirmFoldersMoveToSelect();
        }

        rightPrimary.onClicked: {
            footerButtons.enabled = false;
            enableConfirmHeader = false;
            footerButtons.rightPrimary.icons.busyIndicatorVisible = true;
            root.createBackups();
        }
    }

    Connections {
        target: backupCandidatesComponentAccessRef.data

        function onNoneSelected() {
            root.confirmFoldersMoveToSelect();
        }
    }

    Connections {
        target: backupCandidatesComponentAccessRef

        function onBackupsCreationFinished(success) {
            footerButtons.enabled = true;
            enableConfirmHeader = true;
            footerButtons.rightPrimary.icons.busyIndicatorVisible = false;
            root.confirmFoldersMoveToFinal(success);
        }
    }

}
