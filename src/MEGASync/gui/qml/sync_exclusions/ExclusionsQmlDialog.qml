import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Window

import common

import components.images
import components.texts as Texts
import components.buttons as Buttons
import components.checkBoxes
import components.comboBoxes
import components.textFields

import QmlDialog
import ExclusionRulesModel

QmlDialog {
    id: root

    readonly property int dialogMargins: 24
    readonly property int disabledExclusionStatusIndex: 3

    width: 640
    height: 680
    minimumHeight: 680
    minimumWidth: 640
    title: ExclusionsStrings.addExclusions
    visible: false
    modality: Qt.NonModal
    color: ColorTheme.surface1

    Component.onCompleted: {
        x = Screen.width / 2 - width / 2;
        y = Screen.height / 2 - height / 2;
        visible = true;
    }

    AddRuleDialog {
        id: addExclusionRule

        visible: false

        // This instance is created directly in QML (not through DialogOpener /
        // QmlDialogWrapper), so QmlDialog::attachToParentWindow() never runs and
        // no transient parent is wired up automatically. Without it, the dialog's
        // Qt.WindowModal modality has no parent window to block against: on Qt6
        // that behaves as non-modal, so the dialog stops blocking input and slips
        // behind the Manage Exclusions window. Bind it to root explicitly. We use
        // the public slot rather than the transientParent property because that
        // QWindow property is revisioned (2,13) and not exposed at QmlDialog 1.0.
        Component.onCompleted: attachToParentWindow(root)

        onAccepted: {
            if(rulesTable.editIndex === -1){
                syncExclusionsAccess.rulesModel.addNewRule( addExclusionRule.targetType, addExclusionRule.valueType,  addExclusionRule.ruleValue);
            }
            else{
                syncExclusionsAccess.rulesModel.editRule(addExclusionRule.targetType, addExclusionRule.valueType,  addExclusionRule.ruleValue, rulesTable.editIndex);
            }
        }
    }

    Item {
        id: content

        anchors {
            fill: parent
            margins: dialogMargins
        }

        ColumnLayout {
            id: titleDescriptionLayout

            anchors{
                left: parent.left
                right: parent.right
                top: parent.top
            }
            spacing: 4

            Texts.RichText {
                id: manageExclusionTitle

                text: ExclusionsStrings.manageExclusions
                font.pixelSize: Texts.Text.Size.LARGE
                font.weight: Font.DemiBold
                wrapMode: Text.NoWrap
                Layout.preferredWidth: parent.width
            }

            Texts.Text {
                id: manageExclusionDescription

                Layout.preferredWidth: parent.width
                text: ExclusionsStrings.manageExclusionsDescription
                lineHeightMode: Text.FixedHeight
                lineHeight: 18
                font.pixelSize: Texts.Text.Size.NORMAL
            }
        } //ColumnLayout: titleDescriptionLayout

        Rectangle{
            id: horizontalLine

            anchors{
                left: parent.left
                right: parent.right
                top: titleDescriptionLayout.bottom
                topMargin: 12
            }
            height: 1
            color: ColorTheme.borderDisabled
        }

        Texts.RichText {
            id: sizeRulesTitle

            anchors{
                left: parent.left
                right: parent.right
                top: horizontalLine.bottom
                topMargin: 12
            }
            text: ExclusionsStrings.sizeRulesTitle
            font.pixelSize: Texts.Text.Size.LARGE
            font.weight: Font.DemiBold
        }

        Texts.Text {
            id: sizeRulesDescription

            anchors{
                left: parent.left
                right: parent.right
                top: sizeRulesTitle.bottom
                topMargin: 12
            }
            text: ExclusionsStrings.sizeRuleDescription
            Layout.preferredWidth: parent.width
            lineHeightMode: Text.FixedHeight
            lineHeight: 18
            font.pixelSize: Texts.Text.Size.NORMAL
        }

        Item{
            id: sizeRuleRow

            anchors{
                left: parent.left
                right: parent.right
                top: sizeRulesDescription.bottom
                topMargin: 12
            }
            height: 36 + sizeRuleCheckbox.sizes.focusBorderWidth * 2
            CheckBox {
                id: sizeRuleCheckbox

                anchors {
                    top: parent.top
                    topMargin: 5 + sizeRuleCheckbox.sizes.focusBorderWidth
                    left: parent.left
                    leftMargin: - sizeRuleCheckbox.sizes.focusBorderWidth
                }
                width: 14 + sizeRuleCheckbox.sizes.focusBorderWidth
                checked: syncExclusionsAccess.sizeExclusionStatus !== disabledExclusionStatusIndex
                onCheckStateChanged: {
                    sizeLimitComboBox.enabled = checked;
                    upperLimitValue.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.smallerThan);
                    upperLimitUnit.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.smallerThan);
                    andText.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText === ExclusionsStrings.outsideOf);
                    lowLimitUnit.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.biggerThan);
                    lowLimitValue.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.biggerThan);
                    syncExclusionsAccess.sizeExclusionStatus = (checked)? sizeLimitComboBox.currentIndex : disabledExclusionStatusIndex
                }
                focus: true
            }

            Texts.Text {
                id: checkBoxText

                anchors {
                    verticalCenter: parent.verticalCenter
                    left: sizeRuleCheckbox.right
                    leftMargin: 8
                }
                text: ExclusionsStrings.sizeRule
                handlePress: true
                lineHeightMode: Text.FixedHeight
                lineHeight: 20
                font.pixelSize: Texts.Text.Size.MEDIUM
                font.bold: Font.DemiBold
                textMouseArea.cursorShape: Qt.PointingHandCursor
                textMouseArea.onClicked: {
                    sizeRuleCheckbox.checked = (!sizeRuleCheckbox.checked);
                }

            }

            ComboBox {
                id: sizeLimitComboBox

                anchors {
                    verticalCenter: parent.verticalCenter
                    left: checkBoxText.right
                    leftMargin: 12
                }
                implicitWidth: 170
                popupWidth: 210
                currentIndex: syncExclusionsAccess.sizeExclusionStatus === disabledExclusionStatusIndex ? 0 : syncExclusionsAccess.sizeExclusionStatus
                enabled: sizeRuleCheckbox.checked
                model: [
                    ExclusionsStrings.biggerThan,
                    ExclusionsStrings.smallerThan,
                    ExclusionsStrings.outsideOf]
                onActivated:{
                    syncExclusionsAccess.sizeExclusionStatus = currentIndex;
                }
                onCurrentTextChanged: {
                    upperLimitValue.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.smallerThan);
                    upperLimitUnit.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.smallerThan);
                    andText.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText === ExclusionsStrings.outsideOf);
                    lowLimitUnit.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.biggerThan);
                    lowLimitValue.enabled = sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText !== ExclusionsStrings.biggerThan);
                }
            }

            TextField {
                id: lowLimitValue

                anchors {
                    bottom: sizeLimitComboBox.bottom
                    bottomMargin: 1
                    left: sizeLimitComboBox.right
                    leftMargin: 8 - sizeLimitComboBox.sizes.focusBorderWidth - lowLimitValue.sizes.focusBorderWidth
                }
                sizes.iconMargin: 6
                selectAllOnFocus: true
                text:  Utilities.formatNumber(syncExclusionsAccess.minimumAllowedSize, 2)
                enabled: sizeRuleCheckbox.checked
                implicitWidth: 48
                colors.border: ColorTheme.borderStrongSelected
                horizontalAlignment: TextInput.AlignRight
                // RegularExpressionValidator to validate numbers from 1 to 999 with up to two decimal places
                validator: RegularExpressionValidator {
                    regularExpression: RegexExpressions.allow3DigitsOnly
                }

                onTextChanged: {
                    var maxLength =(text.indexOf('.') !== -1)? 4 : 3;
                    if(text.length > maxLength){
                        text = text.substring(0, maxLength);
                    }
                }
                onEditingFinished: {
                    saveValue();
                }

                function saveValue() {
                    if (enabled && text.trim() !== "" && parseFloat(text) > 0){
                        syncExclusionsAccess.minimumAllowedSize = text;
                    }
                    else {
                        text = 1;
                    }
                }
            }

            ComboBox {
                id: lowLimitUnit

                anchors {
                    bottom: sizeLimitComboBox.bottom
                    left: lowLimitValue.right
                    leftMargin: 8 - lowLimitUnit.sizes.focusBorderWidth - lowLimitValue.sizes.focusBorderWidth
                }
                implicitWidth: 65
                popupWidth: 107
                currentIndex: syncExclusionsAccess.minimumAllowedUnit
                enabled: sizeRuleCheckbox.checked
                model: [
                    ExclusionsStrings.byteUnit,
                    ExclusionsStrings.kiloByte,
                    ExclusionsStrings.megaByte,
                    ExclusionsStrings.gigaByte]
                onActivated:{
                    syncExclusionsAccess.minimumAllowedUnit = currentIndex;
                }
            }

            Texts.Text {
                id: andText

                anchors {
                    verticalCenter: parent.verticalCenter
                    left: lowLimitUnit.right
                    leftMargin: 8 - lowLimitUnit.sizes.focusBorderWidth
                }
                enabled: sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText === ExclusionsStrings.outsideOf)
                text: ExclusionsStrings.and
                lineHeightMode: Text.FixedHeight
                lineHeight: 20
                font.pixelSize: Texts.Text.Size.MEDIUM
                font.bold: Font.DemiBold
            }

            TextField {
                id: upperLimitValue

                anchors {
                    bottom: sizeLimitComboBox.bottom
                    bottomMargin: 1
                    left: andText.right
                    leftMargin: 8 - upperLimitValue.sizes.focusBorderWidth
                }
                implicitWidth: 48
                text: Utilities.formatNumber(syncExclusionsAccess.maximumAllowedSize, 2)
                colors.border: ColorTheme.borderStrongSelected
                horizontalAlignment: TextInput.AlignRight
                enabled: sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText === ExclusionsStrings.outsideOf)
                validator: RegularExpressionValidator {
                    regularExpression: RegexExpressions.allow3DigitsOnly
                }
                sizes.iconMargin: 6
                selectAllOnFocus: true
                onTextChanged: {
                    var maxLength =(text.indexOf('.') !== -1)? 4 : 3;
                    if(text.length > maxLength){
                        text = text.substring(0, maxLength);
                    }
                }
                onEditingFinished: {
                    saveValue();
                }

                function saveValue() {
                    if (enabled && text.trim() !== "" && parseFloat(text) > 0){
                        syncExclusionsAccess.maximumAllowedSize = text;
                    }
                    else {
                        text = 1;
                    }
                }
            }

            ComboBox {
                id: upperLimitUnit

                anchors {
                    bottom: sizeLimitComboBox.bottom
                    left: upperLimitValue.right
                    leftMargin: 8 - upperLimitValue.sizes.focusBorderWidth - upperLimitUnit.sizes.focusBorderWidth
                }
                implicitWidth: 65
                popupWidth: 107
                currentIndex: syncExclusionsAccess.maximumAllowedUnit
                enabled: sizeRuleCheckbox.checked && (sizeLimitComboBox.currentText === ExclusionsStrings.outsideOf)

                model: [
                    ExclusionsStrings.byteUnit,
                    ExclusionsStrings.kiloByte,
                    ExclusionsStrings.megaByte,
                    ExclusionsStrings.gigaByte]
                onActivated:{
                    syncExclusionsAccess.maximumAllowedUnit = currentIndex;
                }
            }
        }

        Item{
            id: sizeHint

            anchors{
                top: sizeRuleRow.bottom
                topMargin: 12
                left: parent.left
                right: parent.right
            }
            visible: sizeLimitComboBox.currentText === ExclusionsStrings.outsideOf
            SvgImage{
                id: hintIcon

                anchors{
                    verticalCenter: parent.verticalCenter
                    left: parent.left
                }
                source: Images.info
                sourceSize: Qt.size(16, 16)
            }

            Texts.Text {
                id: hintText

                anchors{
                    verticalCenter: parent.verticalCenter
                    left: hintIcon.right
                    leftMargin: 8
                }
                text: ExclusionsStrings.hintText
                lineHeightMode: Text.FixedHeight
                lineHeight: 18
                font.pixelSize: Texts.Text.Size.NORMAL
                verticalAlignment: Text.AlignVCenter
            }
        } // sizeHint

        Texts.RichText {
            id: nameRulesTitle

            text: ExclusionsStrings.excludeByName
            anchors{
                left: parent.left
                right: parent.right
                top: sizeHint.visible? sizeHint.bottom :sizeRuleRow.bottom
                topMargin: 24
            }
            font.pixelSize: Texts.Text.Size.LARGE
            font.weight: Font.DemiBold
        }

        Item{
            id: nameRulesDescriptionItem

            anchors{
                left: parent.left
                right: parent.right
                top: nameRulesTitle.bottom
                topMargin: 8
            }
            implicitHeight: 24

            Texts.Text {
                id: nameRulesDescription

                anchors{
                    verticalCenter: parent.verticalCenter
                    left: parent.left
                }
                text: ExclusionsStrings.nameRulesDescription
                Layout.preferredWidth: parent.width
                lineHeightMode: Text.FixedHeight
                lineHeight: 18
                font.pixelSize: Texts.Text.Size.NORMAL
            }

            Texts.HighlightedText{
                id: folderName

                radius:4
                horizontalPadding: 6
                verticalPadding: 3
                iconColor: ColorTheme.iconPrimary
                anchors{
                    verticalCenter: parent.verticalCenter
                    left: nameRulesDescription.right
                    leftMargin: 8
                }
                font.bold: Font.DemiBold
                iconSource: Images.refresh
                backgroundColor: ColorTheme.surface2
                text: syncExclusionsAccess.folderName
            }
        } //nameRulesDescriptionItem

        RulesTable{
            id: rulesTable

            anchors{
                left: parent.left
                right: parent.right
                top: nameRulesDescriptionItem.bottom
                bottom: doneButton.top
                bottomMargin: 30
                topMargin: 8
            }
            onEditRuleClicked: {
                addExclusionRule.targetType = rulesTable.editRuleTarget
                addExclusionRule.valueType = rulesTable.editRuleProperty;
                addExclusionRule.ruleValue = rulesTable.editRuleValue;
                addExclusionRule.targetEnabled = (rulesTable.editRuleTarget !== ExclusionRulesModel.EXTENSION);
                addExclusionRule.valueTypeEnabled = (rulesTable.editRuleTarget !== ExclusionRulesModel.EXTENSION);
                addExclusionRule.visible = true;

                if(rulesTable.editIndex === -1) {
                    addExclusionRule.title = ExclusionsStrings.addExclusion;
                    addExclusionRule.headTitle = ExclusionsStrings.addExclusion;
                }
                else {
                    addExclusionRule.title = ExclusionsStrings.editExclusion;
                    addExclusionRule.headTitle = ExclusionsStrings.editExclusion;
                }
            }
        }

        Buttons.PrimaryButton {
            id: doneButton

            anchors.right: parent.right
            anchors.bottom: parent.bottom
            text: ExclusionsStrings.done
            onClicked: {
                upperLimitValue.saveValue();
                lowLimitValue.saveValue();

                syncExclusionsAccess.rulesModel.applyChanges();
                root.accepted();
                root.close();
            }
        }

        Buttons.OutlineButton {
            id: restoreButton

            anchors.left: parent.left
            anchors.bottom: parent.bottom
            text: ExclusionsStrings.restoreDefaults
            visible: !syncExclusionsAccess.isDefault
            onClicked: {
                syncExclusionsAccess.restoreDefaults();
                root.accepted();
                root.close();
            }
        }
    } // Item: content
} // root

