import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import common

import components.pages

import BackupCandidatesProxyModel
import BackupCandidates

Item {
    id: root

    property alias footerButtons: footerButtonsItem
    readonly property int folderContentDesignMinimumSize: 266
    readonly property int nonErrorStateFolderConfirmSpacing: 77

    implicitHeight: layoutItem.height + Constants.defaultComponentSpacing

    Column {
        id: layoutItem

        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }

        ConfirmFoldersContent {
            id: contentItem

            width: parent.width
            height: Math.max(folderContentDesignMinimumSize, contentItem.implicitHeight)
        }

        Item {
            height: contentItem.errorBanner.visible ? Constants.defaultComponentSpacing : nonErrorStateFolderConfirmSpacing
            width: parent.width
        }

        Item { // trick: wrapper to avoid the anchoring colision (inside the footerbuttons) with the layout manager. that's the only purpose.
            height: footerButtonsItem.height
            width: parent.width

            FooterButtons {
                id: footerButtonsItem

                leftPrimary.visible: false
                leftSecondary {
                    text: Strings.setExclusions
                    visible: true
                    enabled: backupCandidatesAccess.globalError === BackupCandidates.NONE
                                || backupCandidatesAccess.globalError === BackupCandidates.SDK_CREATION
                }
                rightTertiary.visible: true
                rightPrimary {
                    text: BackupsStrings.backUp
                    icons.source: Images.database
                    enabled: backupCandidatesAccess.globalError === BackupCandidates.NONE
                                || backupCandidatesAccess.globalError === BackupCandidates.SDK_CREATION
                }
            }
        }

        Item {
            height: Constants.defaultComponentSpacing
            width: parent.width
        }
    }
}
