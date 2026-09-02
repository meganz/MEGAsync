import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import common

import components.textFields
import components.images
import components.pages

import onboard

FooterButtonsPage {
    id: root

    property alias deviceNameTextField: deviceNameTextFieldComp

    footerButtons.rightSecondary.visible: false
    footerButtons.leftPrimary.visible: false

    ColumnLayout {
        id: mainLayout

        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        spacing: 12

        HeaderTexts {
            id: headerItem

            title: OnboardingStrings.setUpMEGA
            description: OnboardingStrings.deviceNameDescription
        }

        SvgImage {
            id: image

            Layout.topMargin: 24
            source: Images.pcMega
            sourceSize: Qt.size(64, 64)
        }

        TextField {
            id: deviceNameTextFieldComp

            Layout.leftMargin: Constants.focusAdjustment
            Layout.rightMargin: Constants.focusAdjustment
            Layout.preferredWidth: parent.width + 2 * Constants.focusBorderWidth
            title: OnboardingStrings.deviceName
            hint.icon: ""
            sizes: LargeSizes {}
        }
    }
}
