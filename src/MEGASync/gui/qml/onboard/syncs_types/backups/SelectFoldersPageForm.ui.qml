import QtQuick
import QtQuick.Layouts

import common

import components.accountData
import components.pages

import backups

import onboard

import BackupCandidatesProxyModel

FooterButtonsPage {
    id: root

    footerButtons.rightPrimary {
        text: BackupsStrings.backUp
        icons.source: Images.database
        enabled: backupCandidatesAccess.checkAllState !== Qt.Unchecked
    }

    ColumnLayout {
        id: selectFolderLayout

        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            bottom: footerButtons.top
            bottomMargin: selectFolderLayout.spacing
        }

        spacing: Constants.defaultComponentSpacing

        HeaderTexts {
            id: headerItem

            title: OnboardingStrings.selectBackupFoldersTitle
            description: BackupsStrings.selectBackupFoldersDescription
        }

        SelectTable {
            id: backupsTable

            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
