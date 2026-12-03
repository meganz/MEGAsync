import QtQuick

import syncs

import SyncsComponents
import SyncInfo
import ServiceUrls

SelectiveSyncPageForm {
    id: root

    anchors {
        left: parent.left
        right: parent.right
        top: parent.top
    }

    // added to avoid qml warning.
    function setInitialFocusPosition() { }

    signal selectiveSyncMoveToBack
    signal selectiveSyncMoveToSuccess
    signal fullSyncMoveToSuccess

    localFolderChooser.folderField {
        hint {
            text: syncsDataAccess.localError
            visible: syncsDataAccess.localError.length !== 0
        }
        error: syncsDataAccess.localError.length !== 0
    }

    remoteFolderChooser.folderField {
        hint {
            text: syncsDataAccess.remoteError
            visible: syncsDataAccess.remoteError.length !== 0
        }
        error: syncsDataAccess.remoteError.length !== 0
    }

    localFolderChooser.onButtonClicked: {
        syncsComponentAccess.chooseLocalFolderButtonClicked(localFolderChooser.chosenPath);
    }

    localFolderChooser.onPressed: {
        syncsComponentAccess.chooseLocalFolderButtonClicked(localFolderChooser.chosenPath);
    }

    remoteFolderChooser.onButtonClicked: {
        syncsComponentAccess.chooseRemoteFolderButtonClicked();
    }

    remoteFolderChooser.onPressed: {
        syncsComponentAccess.chooseRemoteFolderButtonClicked();
    }

    helpLink.url: serviceUrlsAccess.getCreateSyncHelpUrl()

    function enableScreen() {
        root.enabled = true;
        footerButtons.rightPrimary.icons.busyIndicatorVisible = false;
    }

    footerButtons {
        leftPrimary.onClicked: {
            syncsComponentAccess.exclusionsButtonClicked(localFolderChooser.chosenPath);
        }

        rightSecondary.onClicked: {
            if (syncsDataAccess.syncOrigin === SyncInfo.ONBOARDING_ORIGIN) {
                root.selectiveSyncMoveToBack();
            }
            else {
                window.close();
            }
        }

        rightPrimary.onClicked: {
            root.enabled = false;
            footerButtons.rightPrimary.icons.busyIndicatorVisible = true;
            syncsComponentAccess.syncButtonClicked(localFolderChooser.chosenPath, remoteFolderChooser.chosenPath);
        }
    }

    Connections {
        id: syncsComponentAccessConnection

        target: syncsComponentAccess
        enabled: root.enabled

        function onLocalFolderChosen(localFolderPath) {
            localFolderChooser.chosenPath = localFolderPath;
        }

        function onRemoteFolderChosen(remoteFolderPath) {
            remoteFolderChooser.chosenPath = remoteFolderPath;
        }
    }

    Connections {
        target: syncsDataAccess

        function onSyncSetupSuccess(isFullSync) {
            enableScreen();

            if (isFullSync) {
                root.fullSyncMoveToSuccess();
            }
            else {
                root.selectiveSyncMoveToSuccess();
            }
        }

        function onSyncSetupFailed() {
            enableScreen();
        }
    }

    Connections {
        target: window

        function onInitializePageFocus() {
            localFolderChooser.forceActiveFocus();
        }
    }
}
