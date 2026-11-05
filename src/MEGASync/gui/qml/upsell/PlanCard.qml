import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import common

import components.texts as Texts
import components.chips as Chips
import components.buttons

Rectangle {
    id: root

    readonly property real planDefaultWidth: 156
    readonly property real cardRadius: 8
    readonly property real contentMargin: 12
    readonly property real contentSpacing: 8
    readonly property real totalNumContentSpacing: 4
    readonly property real titleLineHeight: 20
    readonly property real priceLineHeight: 30
    readonly property real pricePeriodLineHeight: 18
    readonly property real discountLineHeight: 18
    readonly property real priceSpacing: 0
    readonly property real bottomSpacing: 4
    readonly property real buttonHeight: 26
    readonly property real bottomTextsSpacing: 4
    readonly property real tryProFlexiLineHeight: 16
    readonly property int borderWidthDefault: 1
    readonly property int borderWidthRecommended: 2

    property bool recommended: false
    property bool currentPlan: false
    property bool monthly: false
    property bool billingCurrency: false
    property bool showProFlexiMessage: false
    property bool showOnlyProFlexi: false
    property string currencyName: ""
    property string name: ""
    property string gbStorage: ""
    property string gbTransfer: ""
    property string priceAfterTax: ""
    property string priceBeforeTax: ""
    property string totalPriceWithoutDiscount: ""
    property string monthlyPriceWithDiscount: ""
    property string monthlyBasePrice:""
    property string buttonName: ""
    property bool hasDiscount: false
    property int discountPercentage: 0
    property int discountMonths: 0
    property bool isHighlighted: false
    property bool hasTax: true


    property string billedText: {
        root.currencyName.length === 0
            ? (root.monthly ? UpsellStrings.perMonth : UpsellStrings.billedYearlyWithoutBillingCurrency)
            : (root.monthly
                ? UpsellStrings.perMonthWithBillingCurrency.arg(root.currencyName)
                : UpsellStrings.billedYearlyWithBillingCurrency.arg(root.currencyName))
    }


    signal buyButtonClicked()

    function getChipBackgroundColor() {
        if (root.currentPlan) {
            return ColorTheme.notificationInfo;
        }
        else if(root.hasDiscount) {
            return ColorTheme.brandDefault;
        }
        else if (root.recommended) {
            return ColorTheme.brandContainerDefault;
        }
        else {
            return "transparent";
        }
    }

    function getChipTextColor() {
        if (root.currentPlan ) {
            return ColorTheme.textInfo;
        }
        else if(root.hasDiscount) {
            return ColorTheme.textOnColor;
        }
        else if (root.recommended) {
            return ColorTheme.textBrand;
        }
        else {
            return "transparent";
        }
    }

    function getChipText() {
        if (root.currentPlan) {
            return UpsellStrings.currentPlan;
        }
        else if(root.hasDiscount) {
            return UpsellStrings.discountLabel(root.discountMonths).arg(root.discountPercentage);
        }
        else if (root.recommended) {
            return UpsellStrings.recommended;
        }
        return "";
    }
    function updateBilledPeriodText() {
        if (!billedPeriodInfoText.enabled) {
            billedPeriodInfoText.text = root.billedText;
        }
    }

    implicitWidth: Math.max(contentColumn.implicitWidth, root.planDefaultWidth) + (2 * root.contentMargin)
    implicitHeight: contentColumn.implicitHeight + (2 * root.contentMargin)

    width: implicitWidth
    height: implicitHeight

    border {
        width: root.isHighlighted && root.enabled ? root.borderWidthRecommended : root.borderWidthDefault
        color: root.isHighlighted && root.enabled ? ColorTheme.borderBrand : ColorTheme.borderStrong
    }
    radius: root.cardRadius
    color: ColorTheme.pageBackground

    ColumnLayout {
        id: contentColumn

        spacing: root.contentSpacing

        anchors.margins: root.contentMargin
        anchors.fill: parent
        height: implicitHeight

        Column {
            id: nameColumn

            spacing: root.contentSpacing
            width: parent.width
            height: implicitHeight

            Texts.Text {
                id: titleText

                font {
                    family: FontStyles.poppinsFontFamily
                    pixelSize: Texts.Text.Size.LARGE
                    weight: Font.DemiBold
                }
                lineHeight: root.titleLineHeight
                lineHeightMode: Text.FixedHeight
                text: root.name
                enabled: root.enabled && !root.showOnlyProFlexi
            }

            Chips.Chip {
                id: recommendedChip

                sizes: Chips.SmallSizes {}
                text: getChipText()
                visible: true
                height: 20
                opacity: (root.recommended || root.currentPlan || (root.hasDiscount && root.enabled)) ? 1.0 : 0.0
                colors {
                    background: getChipBackgroundColor()
                    border: getChipBackgroundColor()
                    text: getChipTextColor()
                }
            }
        }

        Column {
            id: priceColumn

            spacing: root.priceSpacing
            width: parent.width
            height: implicitHeight

            Texts.SecondaryText {
                id: priceTextWithDiscount

                visible: true // // Changing Visibility should be done first to ensure values are updated
                lineHeight: root.discountLineHeight
                lineHeightMode: Text.FixedHeight
                text: root.hasDiscount && root.monthlyBasePrice.length ? root.monthlyBasePrice : UpsellStrings.only
                font.strikeout: priceTextWithDiscount.text !== UpsellStrings.only
                width: parent.width
            }

            Texts.Text {
                id: priceText

                font {
                    family: FontStyles.poppinsFontFamily
                    pixelSize: Texts.Text.Size.EXTRA_LARGE
                    weight: Font.Bold
                }
                lineHeight: root.priceLineHeight
                lineHeightMode: Text.FixedHeight
                text: root.priceBeforeTax
                width: parent.width
                enabled: root.enabled && !root.showOnlyProFlexi
            }

            Texts.SecondaryText {
                id: billedPeriodInfoText

                lineHeight: root.pricePeriodLineHeight
                lineHeightMode: Text.FixedHeight
                rawText: root.billedText
                width: parent.width
                enabled: root.enabled && !root.showOnlyProFlexi
            }

            Texts.SecondaryText {
                id: pricePerMonthText

                lineHeight: root.pricePeriodLineHeight
                lineHeightMode: Text.FixedHeight
                rawText: UpsellStrings.pricePerMonthAfterTax.arg(root.priceAfterTax)
                font.weight: Font.DemiBold
                width: parent.width
                enabled: root.enabled && !root.showOnlyProFlexi
                visible: root.hasTax
            }
        }

        // spacer item
        Item {
            Layout.fillHeight: true
            Layout.preferredHeight: 0
        }

        Column {
                id: bottomTextsColumn

                Layout.fillWidth: true
                spacing: root.showProFlexiMessage ? root.bottomTextsSpacing : 0
                height: implicitHeight

                Column {
                    id: storageTransferTextColumn

                    width: bottomTextsColumn.width
                    enabled: root.enabled && !root.showOnlyProFlexi
                    spacing: root.bottomSpacing
                    height: implicitHeight

                    Texts.Text {
                        id: storageText

                        font.weight: Font.DemiBold
                        text: UpsellStrings.storage.arg(gbStorage)
                        onTextChanged: {
                            // When the component is disabled, the text is not being updated.
                            // Force to update the text when the component is disabled.
                            Qt.callLater(updateBilledPeriodText);
                        }
                    }

                    Texts.Text {
                        id: transferText

                        font.weight: Font.DemiBold
                        text: UpsellStrings.transfer.arg(gbTransfer)
                    }
                }

                Texts.SecondaryText {
                    id: tryProFlexiText

                    width: bottomTextsColumn.width
                    lineHeight: root.tryProFlexiLineHeight
                    lineHeightMode: Text.FixedHeight
                    font {
                        pixelSize: Texts.Text.Size.SMALL
                        bold: root.showOnlyProFlexi
                    }
                    color: {
                        if (root.showOnlyProFlexi) {
                            return ColorTheme.textPrimary;
                        }
                        else {
                            return enabled ? ColorTheme.textSecondary : ColorTheme.textDisabled;
                        }
                    }
                    underlineLink: true
                    manageClick: true
                    rawText: UpsellStrings.tryProFlexi
                    visible: root.showProFlexiMessage
                    onLinkClicked: {
                        upsellComponentAccess.linkTryProFlexiClicked();
                    }
                }
            }

        // spacer item
        Item {
            Layout.fillHeight: true
            Layout.preferredHeight: 0
        }

        Column {
            id: buyButtonContainer

            Layout.fillWidth: true
            height: implicitHeight

            RowLayout {
                id: buyButtonRowLayout

                width: buyButtonContainer.width
                height: implicitHeight

                PrimaryButton {
                    id: buyButton

                    sizes {
                        fillWidth: true
                        textFontSize: Texts.Text.Size.NORMAL
                    }

                    Layout.fillWidth: true
                    height: root.buttonHeight + 2 * Constants.focusBorderWidth
                    text: UpsellStrings.buyPlan.arg(root.buttonName)
                    onClicked: {
                        root.buyButtonClicked();
                    }
                    visible: root.isHighlighted && parent.enabled
                }

                OutlineButton {
                    sizes {
                        fillWidth: true
                        textFontSize: Texts.Text.Size.NORMAL
                    }

                    Layout.fillWidth: true
                    height: root.buttonHeight + 2 * Constants.focusBorderWidth
                    text: UpsellStrings.buyPlan.arg(root.buttonName)
                    onClicked: {
                        root.buyButtonClicked();
                    }
                    visible: !buyButton.visible
                    enabled: root.enabled && !root.showOnlyProFlexi
                }
            }
        }
    }
}
