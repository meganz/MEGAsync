import QtQuick

import LoginController

RegisterPageForm {
    id: root

    nextButton.onClicked: {
        if(registerContent.error()) {
            return;
        }

        loginControllerAccess.createAccount(registerContent.email.text.trim(),
                                            registerContent.password.text,
                                            registerContent.firstName.text,
                                            registerContent.lastName.text);
        window.creatingAccount = true;
    }

    loginButton.onClicked: {
        loginControllerAccess.state = LoginController.LOGGED_OUT;
    }

    Connections {
        target: window

        function onInitializePageFocus() {
            registerContent.firstName.forceActiveFocus();
        }
    }

}
