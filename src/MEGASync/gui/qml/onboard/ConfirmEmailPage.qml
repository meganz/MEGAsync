import QtQuick

import LoginController

import ServiceUrls

ConfirmEmailPageForm {
    id: root

    bodyText2.url: serviceUrlsAccess.getContactSupportUrl()

    changeEmailLinkText.onLinkActivated: {
        loginControllerAccess.state = LoginController.CHANGING_REGISTER_EMAIL;
    }

    Connections {
        target: loginControllerAccess

        function onEmailConfirmed() {
            window.raise();
        }
    }

    Connections {
        target: window

        function onInitializePageFocus() {
            bodyText2.forceActiveFocus();
        }
    }
}
