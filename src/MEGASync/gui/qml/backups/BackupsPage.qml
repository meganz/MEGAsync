import QtQuick

import components.steps

import BackupCandidates

BackupsFlow {
    id: root

    required property var backupsContentItemRef

    selectFoldersPage: Component {
        id: selectFoldersPageComponent

        SelectFoldersPage {
            id: selectFoldersPageItem
        }
    }

    confirmFoldersPage: Component {
        id: confirmFoldersPageComponent

        ConfirmFoldersPage {
            id: confirmFoldersPageItem
        }
    }

    onBackupFlowMoveToFinal: (success) => {
        if (success) {
            backupsContentItemRef.state = backupsContentItemRef.resume;
        }
    }
}
