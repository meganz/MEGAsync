import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic

import common

import components.checkBoxes
import components.texts as Texts
import components.images
import components.buttons as Buttons

import WildCardEnum
import ExclusionRulesModel

Rectangle {
    id: root

    readonly property int tableRadius: 6
    readonly property int filesTargetIndex: 0
    readonly property int defaultContentMargin: 12
    readonly property int typeColumnWidth: 220
    readonly property int propertyColumnWidth: 142
    readonly property int buttonsColumnWidth: 64
    readonly property int minimumValueColumnWidth: 150
    readonly property int verticalScrollBarWidth: 14

    property int  editRuleTarget: 0
    property int  editRuleProperty: 0
    property string  editRuleValue: ""
    property int editIndex: -1
    property int removedIndex: -1
    readonly property int valueColumnWidth: Math.max(minimumValueColumnWidth,
                                                     tableRect.width - typeColumnWidth
                                                     - propertyColumnWidth
                                                     - buttonsColumnWidth
                                                     - verticalScrollBarWidth)
    radius: tableRadius

    function getConfirmationMessage(target, wildcard, value) {
        if (target === ExclusionRulesModel.EXTENSION) {
            return ExclusionsStrings.removeExtension.arg(value);
        }

        const messageMap = {
            [WildCard.CONTAINS]: {
                [ExclusionRulesModel.FILE]: ExclusionsStrings.removeFilesContaining,
                [ExclusionRulesModel.FOLDER]: ExclusionsStrings.removeFoldersContaining,
                [ExclusionRulesModel.FILES_AND_FOLDERS]: ExclusionsStrings.removeFilesFoldersContaining
            },
            [WildCard.ENDSWITH]: {
                [ExclusionRulesModel.FILE]: ExclusionsStrings.removeFilesEnding,
                [ExclusionRulesModel.FOLDER]: ExclusionsStrings.removeFoldersEnding,
                [ExclusionRulesModel.FILES_AND_FOLDERS]: ExclusionsStrings.removeFilesFoldersEnding
            },
            [WildCard.STARTSWITH]: {
                [ExclusionRulesModel.FILE]: ExclusionsStrings.removeFilesBeginning,
                [ExclusionRulesModel.FOLDER]: ExclusionsStrings.removeFoldersBeginning,
                [ExclusionRulesModel.FILES_AND_FOLDERS]: ExclusionsStrings.removeFilesFoldersBeginning
            },
            [WildCard.EQUAL]: {
                [ExclusionRulesModel.FILE]: ExclusionsStrings.removeFilesEqual,
                [ExclusionRulesModel.FOLDER]: ExclusionsStrings.removeFoldersEqual,
                [ExclusionRulesModel.FILES_AND_FOLDERS]: ExclusionsStrings.removeFilesFoldersEqual
            },
            [WildCard.WILDCARD]: {
                [ExclusionRulesModel.FILE]: ExclusionsStrings.removeFilesMatchingWildcard,
                [ExclusionRulesModel.FOLDER]: ExclusionsStrings.removeFoldersMatchingWildcard,
                [ExclusionRulesModel.FILES_AND_FOLDERS]: ExclusionsStrings.removeFilesFoldersMatchingWildcard
            }
        };
        const targetMap = messageMap[wildcard];
        if(targetMap){
            return targetMap[target].arg(value);
        }
        return "";
    }

    signal editRuleClicked

    Layout.preferredWidth: parent.width
    Layout.preferredHeight: height
    height: 242
    width: parent.width

    color: ColorTheme.pageBackground

    Rectangle {
        id: headerRect

        anchors
        {
            left: parent.left
            right: parent.right
            top: parent.top
        }
        implicitHeight: 24 + tableRadius
        color: ColorTheme.surface2
        radius: tableRadius

        Item{
            id: typeColumnHeaderItem

            anchors.left: parent.left
            anchors.top: parent.top
            height: parent.height
            width: root.typeColumnWidth

            CheckBox {
                id: enableAll

                property bool fromModel: false

                anchors{
                    top: parent.top
                    topMargin: 4 - enableAll.sizes.focusBorderWidth
                    left: parent.left
                    leftMargin: root.defaultContentMargin - enableAll.sizes.focusBorderWidth
                }
                implicitWidth: 16

                tristate: true
                checkState: tableView.model.enabledRulesStatus
                onCheckStateChanged: {
                    if(!enableAll.fromModel){
                        tableView.model.enabledRulesStatus = checkState;
                    }
                    enableAll.fromModel = false;
                }

                Component.onCompleted: {
                    enableAll.checkState = tableView.model.enabledRulesStatus;
                }

                Connections {
                    target:  tableView.model

                    function onEnabledRulesStatusChanged() {
                        enableAll.fromModel = true;
                        enableAll.checkState = tableView.model.enabledRulesStatus;
                    }
                }
            }

            Texts.Text {
                id: typeHeaderText

                anchors{
                    top: parent.top
                    topMargin: 6
                    left: enableAll.right
                    leftMargin: root.defaultContentMargin
                }
                text: ExclusionsStrings.typeHeader
                Layout.preferredWidth: parent.width
                lineHeightMode: Text.FixedHeight
                lineHeight: 16
                font.bold: Font.DemiBold
                font.pixelSize: Texts.Text.Size.SMALL
            }
        } // typeColumnHeaderItem

        Item{
            id:  propertyColumnHeaderItem

            height: parent.height
            width: root.propertyColumnWidth
            anchors{
                top: parent.top
                left: typeColumnHeaderItem.right
            }
            Texts.Text {
                id: propertyHeaderText

                anchors{
                    top: parent.top
                    topMargin: 6
                    left: parent.left
                }
                text: ExclusionsStrings.propertyHeader
                Layout.preferredWidth: parent.width
                lineHeightMode: Text.FixedHeight
                lineHeight: 16
                font.bold: Font.DemiBold
                font.pixelSize: Texts.Text.Size.SMALL
            }
        } // propertyColumnHeaderItem
        Item{
            id:  valueColumnHeaderItem

            anchors{
                top: parent.top
                left: propertyColumnHeaderItem.right
            }
            height: parent.height
            width: root.valueColumnWidth

            Texts.Text {
                id: valueHeaderText

                anchors{
                    top: parent.top
                    topMargin: 6
                    left: parent.left
                    leftMargin: 2
                }
                text: ExclusionsStrings.valueHeader
                Layout.preferredWidth: parent.width
                lineHeightMode: Text.FixedHeight
                lineHeight: 16
                font.bold: Font.DemiBold
                font.pixelSize: Texts.Text.Size.SMALL
            }
        } // valueColumnHeaderItem
    } // headerRect

    Rectangle{
        id: tableRect

        anchors{
            left: parent.left
            right: parent.right
            top: headerRect.bottom
            topMargin: -1 * tableRadius
            bottom: footerRect.top
            bottomMargin: -1 * tableRadius
        }
        color:  "transparent"
        z:1

        ListView {
            id: tableView

            anchors{
                fill: parent
            }
            model: syncExclusionsAccess.rulesModel
            focus: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: root.typeColumnWidth + root.propertyColumnWidth
                          + root.valueColumnWidth + root.buttonsColumnWidth
            delegate: Rectangle {
                id: rowItem

                width: tableView.contentWidth
                height: 32
                color: index % 2 === 0 ? ColorTheme.pageBackground : ColorTheme.surface1

                Item {
                    id: firstColumnItem

                    anchors {
                        left: parent.left
                        top: parent.top
                        bottom: parent.bottom
                    }
                    width: root.typeColumnWidth

                    CheckBox {
                        id: ruleCheck

                        implicitWidth: 16
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: root.defaultContentMargin - ruleCheck.sizes.focusBorderWidth
                        manageChecked: true
                        checked: model ? !model.commented : false

                        onClicked: {
                            model.commented = !model.commented;
                        }
                        Keys.onPressed: (event) => {
                            if (event.key === Qt.Key_Return
                                    || event.key === Qt.Key_Enter
                                    || event.key === Qt.Key_Space) {
                                model.commented = !model.commented;
                            }
                        }
                    }

                    Texts.HighlightedText {
                        id: typeText

                        anchors{
                            left: ruleCheck.right
                            leftMargin: root.defaultContentMargin
                            verticalCenter: parent.verticalCenter
                        }
                        maximumAllowedWidth: firstColumnItem.width - ruleCheck.width
                                             - 2 * root.defaultContentMargin - 8
                        backgroundColor: ColorTheme.surface2
                        radius: 4
                        iconSource: model ? Images.imagesExclusionsPath + model.iconName + ".svg" : ""
                        iconSize: Qt.size(16, 16)
                        iconColor: ColorTheme.iconPrimary
                        text: model ? model.type : ""
                    }
                }

                Item {
                    id: propertyColumnItem

                    anchors {
                        left: firstColumnItem.right
                        top: parent.top
                        bottom: parent.bottom
                    }
                    width: root.propertyColumnWidth

                    Texts.HighlightedText{
                        id: propertyText

                        anchors{
                            left: parent.left
                            verticalCenter: parent.verticalCenter
                        }
                        backgroundColor: ColorTheme.notificationInfo
                        radius: 4
                        text: model ? model.property : ""
                    }
                }

                Item {
                    id: valueColumnItem

                    anchors {
                        left: propertyColumnItem.right
                        top: parent.top
                        bottom: parent.bottom
                    }
                    width: root.valueColumnWidth

                    Texts.ElidedText {
                        id: valueText

                        anchors{
                            left: parent.left
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                            leftMargin: 8
                            rightMargin: 8
                        }
                        font.pixelSize: Texts.Text.Size.SMALL
                        text: model ? model.value : ""
                        color: ColorTheme.textPrimary
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                    }
                }

                Item {
                    id: buttonsColumnItem

                    anchors {
                        left: valueColumnItem.right
                        top: parent.top
                        bottom: parent.bottom
                    }
                    width: root.buttonsColumnWidth

                    Buttons.SecondaryButton {
                        id: editButton

                        anchors{
                            left: parent.left
                        }
                        icons.source: Images.editRule
                        sizes: Buttons.SmallSizes {
                            borderLess: true
                        }
                        colors.background: "transparent"
                        onClicked: {
                            editRuleProperty = model.wildcard;
                            editIndex = index;
                            editRuleTarget = model.targetTypeIndex;
                            editRuleValue = model.value;
                            editRuleClicked();
                        }
                    }

                    Buttons.SecondaryButton {
                        id: removeButton

                        anchors{
                            left: editButton.right
                            right: parent.right
                        }
                        sizes: Buttons.SmallSizes {
                            borderLess: true
                        }
                        icons.source: Images.xSquare
                        colors.background: "transparent"
                        colors.borderSelected: "transparent"
                        onClicked: {
                            if(!syncExclusionsAccess.askOnExclusionRemove){
                                tableView.model.removeRow(index);
                                return;
                            }
                            removedIndex = index;

                            let descriptionText = getConfirmationMessage(model.targetTypeIndex, model.wildcard, model.value);
                            syncExclusionsAccess.showRemoveRuleConfirmationMessageDialog(descriptionText);
                        }
                    }
                }
            }

            ScrollBar.vertical: Basic.ScrollBar {
                id: tableScrollBar

                width: root.verticalScrollBarWidth
                padding: 2
                anchors {
                    top: parent.top
                    right: parent.right
                    bottom: parent.bottom
                }
                policy: ScrollBar.AsNeeded

                background: Rectangle {
                    implicitWidth: root.verticalScrollBarWidth
                    implicitHeight: 0
                    color: ColorTheme.pageBackground
                    border.color: "transparent"
                }

                contentItem: Rectangle {
                    implicitWidth: Math.max(0, root.verticalScrollBarWidth - 4)
                    implicitHeight: 10
                    radius: Math.min(width, height) / 2
                    color: tableScrollBar.pressed ? ColorTheme.buttonPrimaryPressed
                                                  : (tableScrollBar.hovered ? ColorTheme.buttonPrimaryHover
                                                                            : ColorTheme.buttonPrimary)
                }
            }
        } // tableView
        Rectangle{
            anchors.fill: tableView
            color: "transparent"
            border.color: ColorTheme.borderStrong
            border.width: 1

        }
    } // tableRect

    Rectangle{
        id: footerRect

        anchors{
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: addRuleButton.height + tableRadius + 2 * 8

        radius: tableRadius
        color: ColorTheme.surface1
        border{
            color: ColorTheme.borderStrong
            width: 1
        }

        Buttons.PrimaryButton {
            id: addRuleButton

            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            sizes: Buttons.SmallSizes{}
            text: ExclusionsStrings.addExclusion
            icons.source: Images.plus
            icons.position:  Buttons.Icon.Position.LEFT
            onClicked: {
                editRuleProperty = 0;
                editIndex = -1;
                editRuleTarget = 0;
                editRuleValue = "";
                editRuleClicked();
            }
        }
    } // footerRect
    Rectangle
    {
        id: tableBorderRect

        anchors.fill: parent
        color:  "transparent"
        border.color:  ColorTheme.borderStrong
        radius: tableRadius
    } // tableBorderRect

    Connections {
        id: rulesModelConnection

        target: syncExclusionsAccess.rulesModel

        function onNewRuleAdded(addedRuleIndex) {
            tableView.positionViewAtIndex(addedRuleIndex, ListView.Center);
        }
    }


    Connections {
        id: syncExclusionsAccessConnection

        target: syncExclusionsAccess

        function onAcceptedClicked() {
            if (removedIndex !== -1) {
                tableView.model.removeRow(removedIndex);
                removedIndex = -1;
            }
        }
    }
}
