import QtQuick

import common

import OnboardingQmlDialog
import SyncInfo

OnboardingQmlDialog {
    id: window

    title: OnboardingStrings.setUpMEGA
    visible: false
    modality: Qt.NonModal
    width: 800
    height: 560
    maximumHeight: 560
    maximumWidth: 800
    minimumHeight: 560
    minimumWidth: 800

    OnboardingFlow {
        id: onboarding

        anchors.fill: parent
    }

    Connections {
        target: window

        function onClosing() {
            syncsComponentAccess.closingOnboardingDialog();
        }
    }
}
