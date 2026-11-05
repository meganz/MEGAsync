import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import components.views

import onboard.syncs_types

import LoginController

StackViewBase {
    id: onboardingFlow

    readonly property string register: "register"
    readonly property string syncs: "syncs"

    state: register

    states: [
        State {
            name: register
            StateChangeScript {
                script: replace(registerComponent);
            }
        },
        State {
            name: syncs
            StateChangeScript {
                script: replace(syncsComponent);
            }
        }
    ]

    Component {
        id: registerComponent

        RegisterFlow {
            width: onboardingFlow.width
            height: onboardingFlow.height
        }
    }

    Component {
        id: syncsComponent

        MainFlow {
            width: onboardingFlow.width
            height: onboardingFlow.height
        }
    }

    Connections{
        target: logoutControllerAccess

        function onLogout() {
            onboarding.state = onboarding.register;
        }
    }
}
