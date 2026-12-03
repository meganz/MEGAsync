import QtQuick

import common

import components.steps

import syncs
import SyncsComponents

SyncsFlow {
    id: root

    required property var syncsContentItemRef

    selectiveSyncPageComponent: selectiveSyncPageComponentItem
    state: root.selectiveSync

    onSyncsFlowMoveToFinal: {
        syncsContentItemRef.state = syncsContentItemRef.resume;
    }

    Component {
        id: selectiveSyncPageComponentItem

        SelectiveSyncPage {
            id: selectiveSyncPage

            footerButtons {
                leftPrimary {
                    text: Strings.setExclusions
                    visible: localFolderChooser.chosenPath.length !== 0
                }

                rightSecondary {
                    visible: true
                }
            }

            onSelectiveSyncMoveToSuccess: {
                root.syncsFlowMoveToFinal(Constants.SyncType.SELECTIVE_SYNC);
            }

            onFullSyncMoveToSuccess: {
                root.syncsFlowMoveToFinal(Constants.SyncType.FULL_SYNC);
            }
        }
    }

}
