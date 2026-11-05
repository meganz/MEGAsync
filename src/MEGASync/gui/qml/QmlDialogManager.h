#ifndef QML_DIALOG_MANAGER_H
#define QML_DIALOG_MANAGER_H

#include <QPointer>
#include <QQmlComponent>
#include <QTimer>

#include <functional>
#include <memory>

class QmlDialogManager: public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static QmlDialogManager* getQmlInstance(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    static std::shared_ptr<QmlDialogManager> instance();

    QmlDialogManager(const QmlDialogManager&) = delete;
    QmlDialogManager& operator=(const QmlDialogManager&) = delete;

    void openGuestDialog();
    bool openOnboardingDialog(bool force = false);

    bool raiseGuestDialog();
    void raiseOnboardingDialog();
    void raiseOrHideInfoGuestDialog(QTimer* dialogTimer, int msec);
    void forceCloseOnboardingDialog();

    // Holds the onboarding/login window back until `messageDialog` closes (set
    // for MessageDialogInfo::deferOnboarding dialogs). Registered rather than
    // looked up because DialogOpener keeps one entry per dialog class: with two
    // message dialogs open it names only the first, maybe an unrelated one.
    void blockOnboardingUntilClosed(QObject* messageDialog);

signals:
    void openOnboardingDialogSignal();

private:
    explicit QmlDialogManager(QObject* parent = nullptr) {}

    // Creates or reuses the onboarding dialog now, skipping the wait below.
    bool showOnboardingDialogNow(bool force);

    // Runs `action` when no message dialog can bury the window it opens: now if
    // none is up, else once the open one closes. Needed because a Wayland client
    // cannot lift a window above an already-mapped one (keepMessageDialogOnTop).
    void runUnblockedByMessageDialog(std::function<void()> action);

    // The single pending action, however many callers ask while the wait lasts.
    QMetaObject::Connection mUnblockedAction;

    // The dialog being waited for, if any.
    QPointer<QObject> mOnboardingBlocker;
};

#endif // QML_DIALOG_MANAGER_H
