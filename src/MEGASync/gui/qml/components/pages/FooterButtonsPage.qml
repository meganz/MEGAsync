import QtQuick

import common

Item {
    id: root

    property alias footerButtons: footerButtonsItem

    function setInitialFocusPosition() {
        window.requestPageFocus();
    }

    FooterButtons {
        id: footerButtonsItem
    }

}
