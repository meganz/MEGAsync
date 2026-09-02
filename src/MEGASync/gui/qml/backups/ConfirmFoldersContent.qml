import QtQuick

import common

import components.texts as Texts
import components.textFields

import BackupCandidates
import BackupCandidatesProxyModel
import QmlDeviceName

Column {
    id: root

    spacing: Constants.defaultComponentSpacing
    property alias errorBanner: notificationItem

    ConfirmTable {
        id: confirmFoldersTable

        width: parent.width
    }

    Texts.BannerText {
        id: notificationItem

        width: parent.width
        showBorder: true
        type: backupCandidatesAccess.globalError === BackupCandidates.SDK_CREATION
                ? Constants.MessageType.ERROR
                : Constants.MessageType.WARNING
        text: backupCandidatesAccess.conflictsNotificationText
        visible: backupCandidatesAccess.globalError !== BackupCandidates.NONE
    }

    TextField {
        id: deviceField

        anchors {
            left: parent.left
            right: parent.right
            leftMargin: Constants.focusAdjustment
            rightMargin: Constants.focusAdjustment
        }
        colors.text: ColorTheme.textPlaceholder
        title: BackupsStrings.backupTo
        leftIconSource: Images.database
        textField.readOnly: true
        textField.text: "/" + deviceName.name

        QmlDeviceName {
            id: deviceName
        }
    }
}

