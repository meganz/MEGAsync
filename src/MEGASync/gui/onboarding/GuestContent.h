#ifndef GUESTCONTENT_H
#define GUESTCONTENT_H

#include "LoginController.h"
#include "QmlDialogWrapper.h"

class GuestContent : public QMLComponent
{
    Q_OBJECT

public:
    explicit GuestContent(QObject *parent = 0);

    QmlModuleType getQmlModuleType() override;

    Q_INVOKABLE void onAboutMEGAClicked();
    Q_INVOKABLE void onPreferencesClicked();
    Q_INVOKABLE void onExitClicked();
    Q_INVOKABLE void onVerifyEmailClicked();
    Q_INVOKABLE void onLogoutClicked();
    Q_INVOKABLE void onSignUpClicked();
    Q_INVOKABLE void onLoginClicked();

protected:
    static void openOnboardingDialog(LoginController::State state);
};

#endif // GUESTCONTENT_H
