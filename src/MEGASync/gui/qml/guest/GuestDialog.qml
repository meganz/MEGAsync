import QtQuick

import common

import GuestQmlDialog

GuestQmlDialog {
    id: window

    // Prevent the guest dialog from fading out while Exit is handing off
    // focus to the confirmation dialog.
    property bool suspendAutoHideOnDeactivate: false

    width: 400
    height: 560
    minimumWidth: 400
    maximumWidth: 400
    minimumHeight: 560
    maximumHeight: 560
    color: "transparent"
    visible: false

    onVisibleChanged:  {
        if (visible) {
            accountStatusControllerAccess.whyAmIBlocked();
        }
    }

    onGuestActiveChanged: (active) => {
        if (active) {
            suspendAutoHideOnDeactivate = false;
            // A re-show can land while the fade-out is still running; its
            // pending hide() would win and the dialog would vanish right
            // after appearing (SNC-4042 / SNC-6633). Becoming active again
            // always cancels any in-flight fade.
            fadeOut.stop();
            window.opacity = 1;
        } else if (!suspendAutoHideOnDeactivate) {
            fadeOut.start();
        } else {
            // Exit handoff: the confirmation dialog is taking focus; keep
            // the guest visible and cancel any in-flight fade.
            fadeOut.stop();
            window.opacity = 1;
        }
    }

    Rectangle {
        id: borderItem

        width: window.width
        height: window.height
        color: ColorTheme.surface1
        radius: 10
        border.color: "#1F000000"
        border.width: 1
    }

    GuestFlow {
        id: guestFlow

        width: window.width
        height: window.height
    }

    PropertyAnimation {
        id: fadeOut

        target: window
        property: "opacity"
        to: 0
        duration: 100

        // onFinished, not onRunningChanged: stopping the animation early
        // (reactivation above) must not hide the window.
        onFinished: {
            window.hide();
            window.opacity = 1;
        }
    }
}
