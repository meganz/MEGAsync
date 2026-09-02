import common

import components.texts as Texts

Texts.RichText {
    id: root

    color: enabled ? ColorTheme.textSecondary : ColorTheme.textDisabled
}
