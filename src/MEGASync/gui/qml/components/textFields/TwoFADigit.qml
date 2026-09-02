import QtQuick
import QtQuick.Controls

import common

import components.textFields
import components.texts as Texts

TextField {
    id: root

    property var next
    property var previous

    height: 72 + 2 * sizes.focusBorderWidth
    width: 60 + 2 * sizes.focusBorderWidth

    textField {
        height: root.height
        padding: 0
        horizontalAlignment: Text.AlignLeft
        verticalAlignment: Text.AlignVCenter
        validator: RegularExpressionValidator { regularExpression: RegexExpressions.digit2FA }
        font {
            pixelSize: Texts.Text.Size.HUGE
            weight: Font.Bold
        }

        onFocusChanged: {
            if(textField.focus) {
                textField.select(0, 1);
            }
        }
    }

    textField.onTextChanged: {
        var isCharacterEntered = textField.text.length !== 0;
        if(isCharacterEntered && next !== undefined) {
            next.focus = true;
        }
        else {
            focus = false;
        }
        textField.horizontalAlignment =
            isCharacterEntered ? TextInput.AlignHCenter : TextInput.AlignLeft;
    }

    onBackPressed: {
        if(previous !== undefined) {
            previous.focus = true;
        }
    }
}
