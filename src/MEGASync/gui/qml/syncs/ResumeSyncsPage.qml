import QtQuick

import common

ResumeSyncsPageForm {
    id: root

    footerButtons {

        rightSecondary.onClicked: {
            syncsComponentAccess.viewSyncsInSettingsButtonClicked();
            window.accept();
        }

        rightPrimary.onClicked: {
            window.accept();
        }
    }

}
