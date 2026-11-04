import QtQuick
import QtQuick.Controls as Qml
import QtQuick.Effects

import common

import components.images
import components.buttons
import components.menus

import components.progressBars
import components.texts as Texts

import onboard

import ApiEnums
import LoginController
import AppState
import FatalEventHandler

Item {
    id: root

    readonly property string stateLoggedOut: "LOGGED_OUT"
    readonly property string stateInProgress: "IN_PROGRESS"
    readonly property string stateInProgressFetchNodes: "IN_PROGRESS_FETCH_NODES"
    readonly property string stateInProgressLoggingIn: "IN_PROGRESS_LOGGING"
    readonly property string stateInProgress2FA: "IN_PROGRESS_2FA"
    readonly property string stateInProgressCreatingAccount: "CREATING_ACCOUNT"
    readonly property string stateInProgressWaitingEmailConfirm: "WAITING_EMAIL_CONFIRMATION"
    readonly property string stateFetchNodesFinished: "FETCH_NODES_FINISHED"
    readonly property string stateBlocked: "BLOCKED"
    readonly property string stateInOnboarding: "IN_ONBOARDING"
    readonly property string stateFatalError: "FATAL_ERROR"
    readonly property int menuPopupSpacing: 4
    readonly property int menuItemOuterTopPadding: 8
    readonly property int menuItemOuterBottomPadding: 8

    property string title: ""
    property bool indeterminate: true
    property double progressValue: 0.0
    property Colors colors: Colors {}

    function getState() {
        if (accountStatusControllerAccess.blockedState) {
            return root.stateBlocked;
        }
        else if (appStateAccess.appState === AppState.FATAL_ERROR) {
            return root.stateFatalError;
        }

        switch(loginControllerAccess.state) {
            case LoginController.LOGGING_IN:
                return root.stateInProgressLoggingIn;
            case LoginController.LOGGING_IN_2FA_REQUIRED:
            case LoginController.LOGGING_IN_2FA_VALIDATING:
            case LoginController.LOGGING_IN_2FA_FAILED:
                return root.stateInProgress2FA;
            case LoginController.CREATING_ACCOUNT:
                return root.stateInProgressCreatingAccount;
            case LoginController.WAITING_EMAIL_CONFIRMATION:
            case LoginController.CHANGING_REGISTER_EMAIL:
                return root.stateInProgressWaitingEmailConfirm;
            case LoginController.FETCHING_NODES:
            case LoginController.FETCHING_NODES_2FA:
                return root.stateInProgressFetchNodes;
            case LoginController.FETCH_NODES_FINISHED:
                return root.stateFetchNodesFinished;
            case LoginController.FETCH_NODES_FINISHED_ONBOARDING:
                return root.stateInOnboarding;
            default:
                return root.stateLoggedOut;
        }
    }

    state: getState()
    states: [
        State {
            name: root.stateLoggedOut
            StateChangeScript {
                script: view.replace(initialPageComponent);
            }
        },
        State {
            name: root.stateFetchNodesFinished
            StateChangeScript {
                script: window.hide();
            }
        },
        State {
            name: root.stateInProgress
            StateChangeScript {
                script: view.replace(progressPageComponent);
            }
        },
        State {
            name: root.stateInProgressFetchNodes
            extend: root.stateInProgress
        },
        State {
            name: root.stateInProgressLoggingIn
            extend: root.stateInProgress
        },
        State {
            name: root.stateInProgressCreatingAccount
            extend: root.stateInProgress
        },
        State {
            name: root.stateInProgressWaitingEmailConfirm
            extend: root.stateInProgress
        },
        State {
            name: root.stateInProgress2FA
            extend: root.stateInProgress
        },
        State {
            name: root.stateBlocked
            StateChangeScript {
                script: view.replace(blockedPageComponent);
            }
        },
        State {
            name: root.stateInOnboarding
            StateChangeScript {
                script: view.replace(settingUpAccountPageComponent);
            }
        },
        State {
            name: root.stateFatalError
            StateChangeScript {
                script: view.replace(sdkFatalErrorComponent);
            }
        }
    ]

    SvgImage {
        id: image

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.topMargin: 16
        anchors.leftMargin: 16
        source: Images.mega
        sourceSize: Qt.size(24, 24)
    }

    IconButton {
        id: menuButton

        anchors{
            top: parent.top
            right: parent.right
            topMargin: 9
            rightMargin: 9
        }

        icons.source: Images.menu
        z: 3

        onClicked: {
            if (menu.visible) {
                menu.close();
            }
            else {
                menuButton.checked = true;
                menu.open();
            }
        }

        KeyNavigation.tab: view.currentItem.leftButton


        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Space
                || event.key === Qt.Key_Enter
                || event.key === Qt.Key_Return) {
                if (!menu.visible) {
                    menuButton.checked = true;
                    menu.focusFirstItemOnOpen = true;
                    menu.open();
                }
                event.accepted = true;
            }
        }
    }

    Qml.Popup {
        id: menu

        // Set when the menu is opened from the keyboard, so the first item takes the focus
        // (as in a native menu). Opened with the mouse, no item is highlighted.
        property bool focusFirstItemOnOpen: false

        modal: true
        dim: true
        focus: true
        padding: menuPopupSpacing
        x: menuButton.x + menuButton.width - width
        y: menuButton.y + menuButton.height + menuPopupSpacing
        // The widest item sets the menu width; every item is then stretched to it below.
        width: Math.max(aboutMenuItem.implicitWidth,
                        preferencesItem.implicitWidth,
                        exitItem.implicitWidth) + leftPadding + rightPadding
        height: menuColumn.implicitHeight + topPadding + bottomPadding
        closePolicy: Qml.Popup.CloseOnEscape | Qml.Popup.CloseOnPressOutside

        Qml.Overlay.modal: Rectangle {
            color: "transparent"
        }

        contentItem: Column {
            id: menuColumn

            spacing: 0
            focus: true

            Accessible.role: Accessible.PopupMenu

            // Arrow, Home and End navigation, as in a menu. The items leave these keys
            // unhandled, so they reach this handler whether an item or the column has focus.
            Keys.onPressed: (event) => {
                const items = [aboutMenuItem, preferencesItem, exitItem];
                const current = items.findIndex((item) => item.activeFocus);
                let next = -1;
                switch (event.key) {
                case Qt.Key_Down:
                    next = current < 0 ? 0 : Math.min(current + 1, items.length - 1);
                    break;
                case Qt.Key_Up:
                    next = current < 0 ? items.length - 1 : Math.max(current - 1, 0);
                    break;
                case Qt.Key_Home:
                    next = 0;
                    break;
                case Qt.Key_End:
                    next = items.length - 1;
                    break;
                default:
                    return;
                }
                items[next].forceActiveFocus(Qt.TabFocusReason);
                event.accepted = true;
            }

            Keys.onTabPressed: (event) => {
                aboutMenuItem.forceActiveFocus(Qt.TabFocusReason);
                event.accepted = true;
            }

            Keys.onBacktabPressed: (event) => {
                exitItem.forceActiveFocus(Qt.BacktabFocusReason);
                event.accepted = true;
            }

            GuestMenuAction {
                id: aboutMenuItem

                width: menuColumn.width
                outerTopPadding: root.menuItemOuterTopPadding
                text: GuestStrings.menuAboutMEGA
                iconSource: Images.megaOutline
                KeyNavigation.tab: preferencesItem
                KeyNavigation.backtab: exitItem

                onTriggered: {
                    menu.close();
                    guestContentAccess.onAboutMEGAClicked();
                    window.hide();
                }
            }

            GuestMenuAction {
                id: preferencesItem

                width: menuColumn.width
                text: GuestStrings.menuSettings
                iconSource: Images.settings
                KeyNavigation.tab: exitItem
                KeyNavigation.backtab: aboutMenuItem

                onTriggered: {
                    menu.close();
                    guestContentAccess.onPreferencesClicked();
                    window.hide();
                }
            }

            GuestMenuAction {
                id: exitItem

                width: menuColumn.width
                outerBottomPadding: root.menuItemOuterBottomPadding
                text: GuestStrings.menuExit
                iconSource: Images.exit
                KeyNavigation.tab: aboutMenuItem
                KeyNavigation.backtab: preferencesItem

                onTriggered: {
                    window.suspendAutoHideOnDeactivate = true;
                    menu.close();
                    guestContentAccess.onExitClicked();
                }
            }
        }

        background: Rectangle {
            implicitWidth: 200
            color: root.colors.menuBackground
            radius: 12
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: "#10000000"
                shadowHorizontalOffset: 4
                shadowVerticalOffset: 8
                // Old DropShadow radius 8: effective blur = shadowBlur * blurMax
                blurMax: 16
                shadowBlur: 0.5
                autoPaddingEnabled: true
            }
        }

        onOpened: {
            // Reset on every opening: otherwise the item focused last time keeps the focus.
            if (focusFirstItemOnOpen) {
                aboutMenuItem.forceActiveFocus(Qt.TabFocusReason);
            }
            else {
                menuColumn.forceActiveFocus(Qt.PopupFocusReason);
            }
            focusFirstItemOnOpen = false;
        }

        onClosed: {
            focusFirstItemOnOpen = false;
            menuButton.checked = false;
            menuButton.forceActiveFocus();
        }
    }

    Qml.StackView {
        id: view

        anchors.fill: parent
        replaceEnter: null
        replaceExit: null
    }

    Component {
        id: initialPageComponent

        BasePage {
            id: initialPage

            title: GuestStrings.logInOrSignUp
            spacing: 48
            showProgressBar: false
            leftButton {
                text: OnboardingStrings.signUp
                onClicked: {
                    guestContentAccess.onSignUpClicked();
                }
            }
            rightButton {
                text: OnboardingStrings.login
                onClicked: {
                    guestContentAccess.onLoginClicked();
                }
            }

            Connections {
                target: window

                function onInitializePageFocus() {
                    leftButton.forceActiveFocus();
                }
            }
        }
    }

    Component {
        id: progressPageComponent

        BasePage {
            id: progressPage

            function getDescription() {
                switch(loginControllerAccess.state) {
                    case LoginController.LOGGING_IN:
                        return OnboardingStrings.statusLogin;
                    case LoginController.LOGGING_IN_2FA_REQUIRED:
                    case LoginController.LOGGING_IN_2FA_VALIDATING:
                    case LoginController.LOGGING_IN_2FA_FAILED:
                        return OnboardingStrings.status2FA;
                    case LoginController.CREATING_ACCOUNT:
                        return OnboardingStrings.statusSignUp;
                    case LoginController.WAITING_EMAIL_CONFIRMATION:
                    case LoginController.CHANGING_REGISTER_EMAIL:
                        return GuestStrings.statusWaitingForEmail;
                    case LoginController.FETCHING_NODES:
                    case LoginController.FETCHING_NODES_2FA:
                        return OnboardingStrings.statusFetchNodes;
                    default:
                        return "";
                }
            }

            description: getDescription()
            showProgressBar: true
            leftButton {
                text: OnboardingStrings.signUp
                enabled: false
                visible: appStateAccess.appState !== AppState.RELOADING
            }
            rightButton {
                text: OnboardingStrings.login
                enabled: false
                visible: appStateAccess.appState !== AppState.RELOADING
            }
            indeterminate: loginControllerAccess.progress === 0
            progressValue: loginControllerAccess.progress
            horizontalMargin: 48
        }
    }

    Component {
        id: blockedPageComponent

        LockedPage {
            id: blockedPage

            Connections {
                target: window

                function onInitializePageFocus() {
                    leftButton.forceActiveFocus();
                }
            }
        }
    }

    Component {
        id: settingUpAccountPageComponent

        BasePage {
            id: settingUpAccountPage

            showProgressBar: false
            title: GuestStrings.loggedInOnboarding
            imageSource: Images.settingUp
            leftButton.visible: false
            rightButton.visible: false
            spacing: 0
            bottomMargin: 150
        }
    }

    Component {
        id: sdkFatalErrorComponent

        BasePage {
            id: fatalErrorPage

            function getUrl(defaultValue) {
                var url = fatalEventHandlerAccess.getErrorReasonUrl();
                if (url.length > 0) {
                    return url;
                }
                else {
                    return defaultValue;
                }
            }

            showProgressBar: false
            imageSource: Images.alertTriangleError
            imageTopMargin: 110
            title: fatalEventHandlerAccess.getErrorTitle()
            description: fatalEventHandlerAccess.getErrorReason()
            descriptionUrl: getUrl(descriptionUrl)
            descriptionFontSize: Texts.Text.Size.NORMAL
            descriptionColor: ColorTheme.textPrimary
            descriptionLineHeight: 18

            leftButton {
                text: fatalEventHandlerAccess.getSecondaryActionLabel()
                visible: leftButton.text !== ""
                icons {
                    position: Icon.Position.LEFT
                }
                onClicked: {
                    fatalEventHandlerAccess.triggerSecondaryAction();
                }
            }
            rightButton {
                text: fatalEventHandlerAccess.getDefaultActionLabel()
                visible: rightButton.text !== ""
                icons {
                    source: Images.imagesPath + fatalEventHandlerAccess.getDefaultActionIcon()
                    position: Icon.Position.LEFT
                }
                onClicked: {                    
                    fatalEventHandlerAccess.triggerDefaultAction();
                }
            }

            Connections {
                target: window

                function onInitializePageFocus() {
                    rightButton.forceActiveFocus();
                }
            }
        }
    }

    Connections {
        target: window

        function onHideRequested() {
            menu.close();
        }
    }
}
