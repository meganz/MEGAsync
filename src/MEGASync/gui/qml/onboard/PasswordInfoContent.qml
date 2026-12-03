import common

import PasswordStrengthChecker

PasswordInfoContentForm {
    id: root

    property alias allChecked: passChecker.allChecked
    property alias validPassword: passChecker.validPassword

    conditionUpperLowerCase.checked: passChecker.upperLowerCaseChecked
    conditionNumberSpecialCharacter.checked: passChecker.numberSpecialCharacterChecked

    PasswordChecker {
        id: passChecker

        password: root.password
    }
}
