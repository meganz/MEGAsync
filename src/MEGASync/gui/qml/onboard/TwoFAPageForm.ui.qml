import QtQuick
import QtQuick.Layouts

import common

import components.buttons
import components.textFields
import components.texts as Texts
import components.pages

import LoginController

StackViewPage {
    id: root

    property alias loginButton: loginButtonItem
    property alias signUpButton: signUpButtonItem
    property alias twoFAField: twoFAItem

    ColumnLayout {
        id: mainColumn

        anchors {
            left: root.left
            right: root.right
            top: root.top
            topMargin: 110
        }
        spacing: contentSpacing

        HeaderTexts {
            id: headerItem

            spacing: contentSpacing / 2
            title: OnboardingStrings.twoFATitle
            titleWrapMode: Text.Wrap
            description: OnboardingStrings.twoFASubtitle
            titleWeight: Font.Normal
            descriptionFontSize: Texts.Text.Size.NORMAL
        }

        TwoFA {
            id: twoFAItem

            Layout.fillWidth: true
            focus: true
        }
    }

    RowLayout {
        id: buttonLayout

        anchors {
            left: root.left
            right: root.right
            bottom: root.bottom
            leftMargin: Constants.focusAdjustment
            rightMargin: Constants.focusAdjustment
            bottomMargin: Constants.defaultWindowMargin + Constants.focusAdjustment
        }

        OutlineButton {
            id: signUpButtonItem

            text: OnboardingStrings.signUp
            Layout.alignment: Qt.AlignLeft
        }

        PrimaryButton {
            id: loginButtonItem

            text: OnboardingStrings.login
            progressValue: loginControllerAccess.progress
            Layout.alignment: Qt.AlignRight
        }
    }

}
