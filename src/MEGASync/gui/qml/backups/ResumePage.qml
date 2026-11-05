import QtQuick

import common

ResumePageForm {
    id: root

    footerButtons {
        rightSecondary.onClicked: {
            backupCandidatesComponentAccess.openBackupsTabInPreferences();
            window.accept();
        }

        rightPrimary.onClicked: {
            window.accept();
        }
    }

}
