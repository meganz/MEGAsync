import QtQuick

import onboard
import onboard.syncs_types

import BackupsComponent
import BackupCandidates
import SyncInfo

BackupsFlow {
    id: root

    required property StepPanel stepPanelRef

    BackupsComponent
    {
        id: backupCandidatesComponentAccess
        Component.onCompleted:
        {
            backupCandidatesComponentAccess.setOrigin(SyncInfo.ONBOARDING_ORIGIN)
        }
    }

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
            backupCandidatesComponentAccessRef: backupCandidatesComponentAccess
        }
    }

    Item {
        id: stepPanelStateWrapper

        readonly property string selectBackupPage: "selectBackupPage"
        readonly property string confirmBackupPage: "confirmBackupPage"

        states: [
            State {
                name: stepPanelStateWrapper.selectBackupPage
                PropertyChanges {
                    target: root.stepPanelRef;
                    state: root.stepPanelRef.step3;
                    step3Text: OnboardingStrings.backupSelectFolders;
                    step4Text: OnboardingStrings.confirm;
                }
            },
            State {
                name: stepPanelStateWrapper.confirmBackupPage
                PropertyChanges {
                    target: root.stepPanelRef;
                    state: {
                        if(backupCandidatesComponentAccess.data.globalError !== BackupCandidates.NONE) {
                            if(backupCandidatesComponentAccess.data.globalError === BackupCandidates.SDK_CREATION) {
                                return root.stepPanelRef.step4Error;
                            }
                            else {
                                return root.stepPanelRef.step4Warning;
                            }
                        }
                        else {
                            return root.stepPanelRef.step4;
                        }
                    }
                    step3Text: OnboardingStrings.backupSelectFolders;
                    step4Text: OnboardingStrings.backupConfirm;
                }
            }
        ]
    }

    onStateChanged: {
        switch(root.state) {
            case root.selectBackup:
                stepPanelStateWrapper.state = stepPanelStateWrapper.selectBackupPage;
                break;
            case root.confirmBackup:
                stepPanelStateWrapper.state = stepPanelStateWrapper.confirmBackupPage;
                break;
            default:
                console.warn("BackupsPage: state does not exist -> " + root.state);
                break;
        }
    }

}
