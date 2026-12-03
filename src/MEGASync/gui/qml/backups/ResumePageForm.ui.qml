import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import common

import components.texts as Texts
import components.buttons
import components.pages

Item {
    id: root

    property alias footerButtons: footerButtonsItem

    implicitHeight: mainLayout.height + Constants.defaultComponentSpacing
    readonly property int imageSpacing: 40
    readonly property int textSpacing: 8
    readonly property int footerButtonsSpacing: 59

    Column {
        id: mainLayout

        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }

        Item {
            height: Constants.defaultComponentSpacing
            width: parent.width
        }

        Image {
            id: image

            source: Images.megaDevices
            sourceSize: Qt.size(120, 120)
        }

        Item {
            height: imageSpacing
            width: parent.width
        }

        Texts.Text {
            id: titleItem

            width: parent.width
            text: BackupsStrings.finalStepBackupTitle
            font {
                pixelSize: Texts.Text.Size.LARGE
                weight: Font.Bold
            }
            wrapMode: Text.Wrap
        }

        Item {
            height: textSpacing
            width: parent.width
        }

        Texts.SecondaryText {
            id: descriptionItem

            width: parent.width
            text: BackupsStrings.finalStepBackup
            font.pixelSize: Texts.Text.Size.MEDIUM
            wrapMode: Text.Wrap
            lineHeight: 20
            lineHeightMode: Text.FixedHeight
        }

        Item {
            height: textSpacing
            width: parent.width
        }

        Texts.SecondaryText {
            id: descriptionItem2

            width: parent.width
            text: BackupsStrings.finalStepBackup2
            font.pixelSize: Texts.Text.Size.MEDIUM
            wrapMode: Text.Wrap
            lineHeight: 20
            lineHeightMode: Text.FixedHeight
            visible: backupCandidatesComponentAccess != null ? !backupCandidatesComponentAccess.comesFromSettings : false
        }

        Item {
            height: footerButtonsSpacing
            width: parent.width
        }

        Item { // trick: wrapper to avoid the anchoring colision (inside the footerbuttons) with the layout manager. that's the only purpose.
            width: parent.width
            height: footerButtonsItem.implicitHeight

            FooterButtons {
                id: footerButtonsItem

                leftPrimary.visible: false
                rightSecondary {
                    text: Strings.viewInSettings
                    visible: backupCandidatesComponentAccess != null ? !backupCandidatesComponentAccess.comesFromSettings : false
                }
                rightPrimary {
                    text: Strings.done
                    icons: Icon {}
                }
            }
        }

        Item {
            height: Constants.defaultComponentSpacing
            width: parent.width
        }
    }
}
