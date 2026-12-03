import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import common

import components.texts as Texts
import components.images
import components.toolTips

FocusScope {
    id: root

    property alias textField: textField
    property alias text: textField.text
    property alias placeholderText: textField.placeholderText
    property alias rightIconMouseArea: rightIconMouseArea
    property alias toolTip: toolTip
    property alias acceptableInput: textField.acceptableInput
    property alias validator: textField.validator
    property alias hint: hintItem
    property alias secondaryHint: secondaryHintItem
    property alias title: titleItem.text
    property alias rightIconVisible: rightIcon.visible
    property alias leftIconColor: leftIcon.color
    property alias leftIconVisible: leftIcon.visible
    property alias horizontalAlignment: textField.horizontalAlignment

    property bool error: false
    property bool secondaryError: false
    property string rightIconSource: ""
    property string leftIconSource: ""

    // Select the whole value when the field gains focus, so the first
    // keystrokes replace it (spinbox-like). Opt-in per field.
    property bool selectAllOnFocus: false

    // Opt-in clear ("x") button rendered left of the right icon while the
    // field has content (SNC-2109).
    property bool clearEnabled: false

    property Sizes sizes: Sizes {}
    property Colors colors: Colors {}

    signal backPressed
    signal pastePressed
    signal returnPressed
    signal accepted
    signal editingFinished
    signal pressed

    height: textField.height
                + ((titleItem.text !== "" && titleItem.visible)
                    ? (titleItem.height + textField.anchors.topMargin)
                    : 0)
                + ((hintItem.text !== "" && hintItem.visible)
                    ? hint.height + hint.anchors.topMargin
                    : 0)
    Layout.preferredHeight: height

    onLeftIconSourceChanged: {
        if (leftIconSource.length > 0) {
            leftIcon.source = leftIconSource
        }
    }

    onRightIconSourceChanged: {
        if (rightIconSource.length > 0) {
            rightIcon.source = rightIconSource
        }
    }

    Texts.Text {
        id: titleItem

        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            leftMargin: sizes.focusBorderWidth
            bottomMargin: sizes.titleBottomMargin
        }
        font.weight: Font.DemiBold
        color: enabled ? colors.title : colors.titleDisabled
    }

    TextField {
        id: textField

        function calculatePaddingWithIcon(iconPresent) {
            var padding = sizes.iconMargin;
            if(iconPresent) {
                padding += sizes.iconWidth + sizes.iconTextSeparation;
            }
            else {
                padding += sizes.focusBorderWidth;
            }
            return padding;
        }

        anchors {
            left: parent.left
            right: parent.right
            top: titleItem.text.length > 0 ? titleItem.bottom : parent.top
            topMargin: sizes.titleSpacing
        }

        selectByMouse: true
        selectionColor: colors.selection
        focus: true
        height: sizes.height + 2 * sizes.focusBorderWidth
        leftPadding: calculatePaddingWithIcon(leftIconSource != "")
        rightPadding: calculatePaddingWithIcon(rightIconSource != "")
                        + (clearIcon.visible ? sizes.iconWidth + sizes.iconTextSeparation : 0)
        topPadding: sizes.padding
        bottomPadding: sizes.padding
        placeholderTextColor: colors.placeholder
        color: enabled ? colors.text : colors.textDisabled
        selectedTextColor: colors.textInverse
        verticalAlignment: TextInput.AlignVCenter

        font {
            pixelSize: Texts.Text.Size.MEDIUM
            family: FontStyles.fontFamily
            styleName: FontStyles.fontStyleName
        }

        onPressed: {
            root.pressed();
        }

        onActiveFocusChanged: {
            if (root.selectAllOnFocus && activeFocus) {
                selectAll();
            }
        }

        onAccepted: {
            root.accepted();
        }
        onEditingFinished: {
            root.editingFinished();
        }
        background: Rectangle {
            id: focusBorder

            anchors {
                left: textField.left
                right: textField.right
                top: textField.top
                bottom: textField.bottom
            }
            radius: sizes.focusBorderRadius
            color: "transparent"
            border {
                color: textField.activeFocus ? colors.focus : "transparent"
                width: sizes.focusBorderWidth
            }

            Rectangle {
                id: backgroundRect

                function getBorderColor() {
                    var color = colors.border;
                    if(!enabled) {
                        color = colors.borderDisabled;
                    }
                    else if(error || secondaryError) {
                        color = colors.borderError;
                    }
                    else if(textField.activeFocus) {
                        color = colors.borderFocus;
                    }
                    return color;
                }

                anchors {
                    top: focusBorder.top
                    left: focusBorder.left
                    right: focusBorder.right
                    rightMargin: sizes.focusBorderWidth
                    topMargin: sizes.focusBorderWidth
                    leftMargin: sizes.focusBorderWidth
                }

                width: textField.width - 2 * sizes.focusBorderWidth
                height: textField.height - 2 * sizes.focusBorderWidth
                radius: sizes.borderRadius
                color: colors.background
                border {
                    color: getBorderColor()
                    width: sizes.borderWidth
                }
            }
        } // Rectangle: focusBorder

        // Icons live outside `background`: Qt 6 delivers pointer events to negative-z
        // children (Controls set background z=-1) AFTER the control itself, so a MouseArea
        // inside the background never receives the press (the TextField eats it).
        SvgImage {
            id: leftIcon

            anchors {
                top: textField.top
                left: textField.left
                topMargin: sizes.iconMargin
                leftMargin: sizes.iconMargin
            }
            color: enabled ? colors.icon : colors.iconDisabled
            sourceSize: sizes.iconSize
            z: 2
        }

        SvgImage {
            id: rightIcon

            anchors {
                top: textField.top
                right: textField.right
                topMargin: sizes.iconMargin
                rightMargin: sizes.iconMargin
            }
            sourceSize: sizes.iconSize
            color: enabled ? colors.icon : colors.iconDisabled
            z: 2

            MouseArea {
                id: rightIconMouseArea

                anchors.fill: parent
                enabled: rightIcon.visible
                cursorShape: rightIcon.visible ? Qt.PointingHandCursor : Qt.ArrowCursor
            }
        }

        SvgImage {
            id: clearIcon

            anchors {
                top: textField.top
                right: rightIcon.visible ? rightIcon.left : textField.right
                topMargin: sizes.iconMargin
                rightMargin: rightIcon.visible ? sizes.iconTextSeparation : sizes.iconMargin
            }
            source: Images.cross
            sourceSize: sizes.iconSize
            color: enabled ? colors.icon : colors.iconDisabled
            visible: root.clearEnabled && textField.text.length > 0
            z: 2

            MouseArea {
                id: clearIconMouseArea

                anchors.fill: parent
                enabled: clearIcon.visible
                cursorShape: clearIcon.visible ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: {
                    textField.clear();
                    textField.forceActiveFocus();
                }
            }
        }

        Keys.onPressed: event => {
            if(event.key === Qt.Key_Backspace) {
                root.backPressed();
            }
            else if((event.key === Qt.Key_V) && (event.modifiers & Qt.ControlModifier)) {
                pastePressed();
            }
            else if(event.key === Qt.Key_Up) {
                textField.cursorPosition = 0;
            }
            else if(event.key === Qt.Key_Down) {
                textField.cursorPosition = textField.text.length;
            }
            else if(event.key === Qt.Key_Return) {
                root.returnPressed();
            }
        }

    } // T.TextField: textField

    Texts.HintText {
        id: hintItem

        anchors {
            left: parent.left
            right: parent.right
            top: textField.bottom
            topMargin: sizes.hintTextMargin
            leftMargin: sizes.focusBorderWidth
            rightMargin: sizes.focusBorderWidth
        }
        type: Constants.MessageType.ERROR
        visible: false
    }

    /*
    We can have two error sources bound to the same text field.
    For instance controller 1 could be bound to hintItem to show error for local folders.
    controller 2 could be bound to secondaryHintItem to show remote error, need to keep property
    binding on both to allow error translation on language change. Both error could be shown
    at the same time.
    */
    Texts.HintText {
        id: secondaryHintItem

        anchors {
            left: parent.left
            right: parent.right
            top: hintItem.bottom
            topMargin: sizes.hintTextMargin
            leftMargin: sizes.focusBorderWidth
            rightMargin: sizes.focusBorderWidth
        }
        type: Constants.MessageType.ERROR
        visible: false
    }

    ToolTip {
        id: toolTip

        text: textField.text
        visible: textField.text
                    && textField.readOnly
                    && textField.contentWidth
                            > textField.width - textField.leftPadding - textField.rightPadding
                    && textField.hovered
    }
}
