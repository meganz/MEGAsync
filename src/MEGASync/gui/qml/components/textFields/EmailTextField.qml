import common

import components.textFields

TextField {
    id: root

    function valid() {
        var validEmailRegex = RegexExpressions.email;
        return text.trim().match(validEmailRegex);
    }

    hint.icon: Images.alertTriangle
}
