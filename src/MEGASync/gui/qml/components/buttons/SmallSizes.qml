import components.texts as Texts

Sizes {
    id: root

    horizontalPadding: borderLess ? 4 : 8
    textFontSize: Texts.Text.Size.NORMAL
    radius: 6
    textLineHeight: 18
    spacing: horizontalPadding
}
