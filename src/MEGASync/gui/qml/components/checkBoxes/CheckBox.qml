import QtQuick
import QtQuick.Controls.Basic as Basic

import common

import components.texts as Texts
import components.images

Basic.CheckBox {
    id: root

    property string url: ""
    property bool manageChecked: false

    property alias textWordWrap: checkLabel.wrapMode

    property Sizes sizes: Sizes {}
    property Colors colors: Colors {}
    property Icons icons: Icons {}
    property Item nextTabItem: null

    function indeterminate() {
        return checkState === Qt.PartiallyChecked;
    }

    // State the checkbox moves to on user interaction. With manageChecked the
    // owner drives `checked` (usually a binding), so the current state is kept.
    function nextState() {
        if(manageChecked) {
            return root.checkState;
        }

        if(root.tristate) {
            if (root.checkState === Qt.Checked) {
                return Qt.Unchecked;
            }
            else if (root.checkState === Qt.Unchecked) {
                return Qt.PartiallyChecked;
            }
            return Qt.Checked;
        }
        return root.checked ? Qt.Unchecked : Qt.Checked;
    }

    function toggleCheckboxState() {
        if(manageChecked) {
            return; // never assign: a JS write would drop the owner's binding
        }
        root.checkState = nextState();
    }

    // Mouse clicks are handled by the native AbstractButton press path (Qt 6 delivers
    // events to negative-z children after the control itself, so a MouseArea below the
    // control never sees them). Route the native toggle through the same rules.
    nextCheckState: nextState

    height: Math.max(contentItem.height, focusRect.height)

    spacing: (text.length === 0) ? 0 : sizes.spacing
    padding: 0
    //By default, the focus rect starts on x:0 and the checkbox indicator on x:sizes.focusBorderWidth (4)
    //If the leftPadding is 0 -> focus rect starts on x:-focusBorderWidh(4) and the checkbox indicator on x:0
    leftPadding: sizes.focusBorderWidth
    activeFocusOnTab: true
    // Take focus on click on every platform (macOS defaults buttons to TabFocus).
    // Keeps the pre-Qt6 behaviour where the click handler forced the focus.
    focusPolicy: Qt.StrongFocus

    contentItem: Texts.RichText {
        id: checkLabel

        anchors.left: indicator.right
        leftPadding: root.spacing
        height: Math.max(contentItem.implicitHeight, indicator.height)
        rawText: root.text
        wrapMode: Text.WordWrap
        fontSizeMode: Text.Fit
        url: root.url
        verticalAlignment: Text.AlignVCenter
        KeyNavigation.tab: root.nextTabItem

        MouseArea {
            id: contentMouseArea

            anchors.fill: parent
            onPressed: (mouse) => { mouse.accepted = false; }
            cursorShape: root.text.length === 0 ? Qt.ArrowCursor : Qt.PointingHandCursor
        }
    }

    indicator: Rectangle {
        id: focusRect

        anchors.left: parent.left
        anchors.leftMargin: root.leftPadding - sizes.focusBorderWidth;
        width: sizes.indicatorWidth + 2 * sizes.focusBorderWidth
        height: focusRect.width
        color: "transparent"
        radius: sizes.focusBorderRadius
        border {
            color: root.enabled
                   ? (root.activeFocus ? ColorTheme.focusColor : "transparent")
                   : "transparent"
            width: sizes.focusBorderWidth
        }

        Rectangle {
            id: checkBoxOutRect

            function getBorderColor() {
                if(!root.enabled) {
                    return colors.borderDisabled;
                }
                else if(root.down) {
                    return colors.borderPressed;
                }
                else if(root.hovered) {
                    return colors.borderHover;
                }
                return colors.border;
            }

            function getBackgroundColor() {
                if(checkState === Qt.Unchecked) {
                    return colors.backgroundUnchecked;
                }
                if(!root.enabled) {
                    return colors.backgroundDisabled;
                }
                else if(root.down) {
                    return colors.backgroundPressed;
                }
                else if(root.hovered) {
                    return colors.backgroundHover;
                }
                else {
                    return colors.background;
                }
            }

            anchors.left: parent.left
            anchors.leftMargin: sizes.focusBorderWidth
            anchors.verticalCenter: parent.verticalCenter
            width: sizes.indicatorWidth
            height: sizes.indicatorWidth
            radius: sizes.indicatorRadius
            border {
                color: checkBoxOutRect.getBorderColor()
                width: sizes.indicatorBorderWidth
            }
            color: root.checked || root.down || indeterminate()
                   ? checkBoxOutRect.getBackgroundColor()
                   : "transparent"

            SvgImage {
                id: image

                anchors.centerIn: parent
                visible: indeterminate() || checked
                source: indeterminate() ? icons.indeterminate : icons.checked
                sourceSize: indeterminate() ? sizes.iconSizeIndeterminate : sizes.iconSize
                color: ColorTheme.iconInverseAccent
            }

        } // Rectangle: checkBoxOutRect

    } // Rectangle: focusRect

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            toggleCheckboxState();
            event.accepted = true;
        }
    }

    // Cursor only: clicks go to the native control (focus + toggle + clicked()).
    MouseArea {
        id: cursorArea

        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        cursorShape: Qt.PointingHandCursor
    }

}
