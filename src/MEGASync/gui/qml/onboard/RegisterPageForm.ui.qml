import QtQuick
import QtQuick.Layouts

import common

import components.buttons
import components.texts as Texts

import LoginController

StackViewPage {
    id: root

    property alias registerContent: registerContentItem
    property alias loginButton: loginButtonItem
    property alias nextButton: nextButtonItem

    enabled: loginControllerAccess.state !== LoginController.CREATING_ACCOUNT

    Column {
        id: mainColumn

        anchors {
            left: root.left
            right: root.right
            top: root.top
        }
        spacing: contentSpacing

        Texts.RichText {
            anchors {
                left: parent.left
                right: parent.right
            }
            font.pixelSize: Texts.Text.Size.LARGE
            rawText: OnboardingStrings.signUpTitle
        }

        RegisterContent {
            id: registerContentItem

            anchors {
                left: parent.left
                right: parent.right
            }
        }
    }

    RowLayout {
        id: buttonsLayout

        anchors {
            left: root.left
            right: root.right
            bottom: root.bottom
            leftMargin: Constants.focusAdjustment
            rightMargin: Constants.focusAdjustment
            bottomMargin: Constants.defaultWindowMargin + Constants.focusAdjustment
        }

        OutlineButton {
            id: loginButtonItem

            text: OnboardingStrings.login
            Layout.alignment: Qt.AlignLeft
        }

        PrimaryButton {
            id: nextButtonItem

            enabled: registerContentItem.firstName.text !== ""
                        && registerContentItem.lastName.text !== ""
                        && registerContentItem.email.text !== ""
                        && registerContentItem.password.validPassword
                        && registerContentItem.confirmPassword.text !== ""
                        && registerContentItem.termsCheckBox.checked
            text: Strings.next
            icons {
                source: Images.arrowRight
                busyIndicatorVisible: loginControllerAccess.state === LoginController.CREATING_ACCOUNT
            }
            Layout.alignment: Qt.AlignRight
        }
    }
}
