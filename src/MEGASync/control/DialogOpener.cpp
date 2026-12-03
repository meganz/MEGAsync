#include "DialogOpener.h"

#include "MessageDialogComponent.h"
#include "MessageDialogData.h"
#include "QmlDialogWrapper.h"

#include <QApplication>
#include <QQuickWindow>
#include <QTimer>

#ifdef Q_OS_WINDOWS
#include <windows.h>
#endif

QList<std::shared_ptr<DialogOpener::DialogInfoBase>> DialogOpener::mOpenedDialogs = QList<std::shared_ptr<DialogOpener::DialogInfoBase>>();
QQueue<std::shared_ptr<DialogOpener::DialogInfoBase>> DialogOpener::mDialogsQueue = QQueue<std::shared_ptr<DialogOpener::DialogInfoBase>>();
QMap<QString, DialogOpener::GeometryInfo> DialogOpener::mSavedGeometries = QMap<QString, DialogOpener::GeometryInfo>();
QElapsedTimer DialogOpener::mForegroundRaiseAllowed;

void DialogOpener::allowForegroundRaise()
{
    mForegroundRaiseAllowed.start();
}

#ifdef Q_OS_WINDOWS
namespace
{
// How long the dialogs opened after an external request may take the foreground: long enough
// for the ones opened asynchronously (e.g. once the nodes of a link are fetched) or in a row.
constexpr qint64 FOREGROUND_RAISE_ALLOWED_MS = 10000;
}

bool DialogOpener::canTakeForeground()
{
    if (mForegroundRaiseAllowed.isValid() &&
        !mForegroundRaiseAllowed.hasExpired(FOREGROUND_RAISE_ALLOWED_MS))
    {
        return true;
    }

    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    return foregroundProcess == GetCurrentProcessId();
}
#endif

DialogBlocker::DialogBlocker(QWidget *parent)
    : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setGeometry(QRect(1,1,1,1));
    open();
}

DialogBlocker::~DialogBlocker()
{
    close();
}

void DialogOpener::showMessageDialog(QPointer<QmlMessageDialogWrapper> wrapper,
                                     QPointer<MessageDialogData> msgInfo)
{
    if (wrapper)
    {
        auto showWrapper = [](QPointer<QmlMessageDialogWrapper> dialog, bool ignoreCloseAll)
        {
#ifdef Q_OS_MACOS
            // If the message dialog is not WindowModal, the parent is not greyed out.
            // So, we use a dummy dialog WindowModal
            if (dialog && dialog->parentWidget())
            {
                auto blocker = new DialogBlocker(dialog->parentWidget());
                dialog->connect(dialog.data(),
                                &QmlDialogWrapperBase::finished,
                                blocker,
                                &QObject::deleteLater);
                dialog->activateWindow();
            }
#endif

            if (!dialog)
            {
                return;
            }

            dialog->setWindowModality(Qt::ApplicationModal);
            auto dialogInfo = showDialogImpl(dialog, false, false);
            if (dialogInfo)
            {
                // The property is stored on the wrapper widget (see
                // QmlDialogWrapper::setShowWhenCreated), the same object read
                // by the ignoreGeometry check in showDialogImpl().
                if (QmlDialogWrapperUtilities::isShowWhenCreated(dialog))
                {
                    emit dialog->wrapper()->dataReady();
                }
                dialogInfo->setIgnoreCloseAllAction(ignoreCloseAll);
            }
        };

        wrapper->connect(wrapper.data(),
                         &QmlDialogWrapperBase::finished,
                         [msgInfo, wrapper, showWrapper]()
                         {
                             if (msgInfo->getFinishFunction())
                             {
                                 msgInfo->getFinishFunction()(msgInfo->result());
                             }

                             removeDialog(wrapper);
                             if (!mDialogsQueue.isEmpty())
                             {
                                 auto queueMsgBox =
                                     std::dynamic_pointer_cast<DialogInfo<QmlMessageDialogWrapper>>(
                                         mDialogsQueue.dequeue());
                                 if (queueMsgBox)
                                 {
                                     showWrapper(queueMsgBox->getDialog(),
                                                 queueMsgBox->ignoreCloseAllAction());
                                 }
                             }
                         });

        QString classType = className<QmlMessageDialogWrapper>();
        auto siblingDialogInfo = findSiblingDialogInfo<QmlMessageDialogWrapper>(classType);
        if (siblingDialogInfo && msgInfo->enqueue())
        {
            auto info = std::make_shared<DialogInfo<QmlMessageDialogWrapper>>();
            info->setDialog(wrapper);
            info->setDialogClass(classType);
            info->setIgnoreCloseAllAction(msgInfo->ignoreCloseAll());
            mDialogsQueue.enqueue(info);
        }
        else
        {
            showWrapper(wrapper, msgInfo->ignoreCloseAll());
        }
    }
}

void DialogOpener::keepMessageDialogOnTop(QWidget* justShown, bool activate)
{
    // A tray popup (the guest dialog, see QmlDialogManager::openGuestDialog) hides itself as
    // soon as it is deactivated: activating the message dialog over it would close it right
    // after it was shown. It opts out of raiseAllDialogs() for the same reason.
    if (justShown)
    {
        auto shownInfo = findDialogInfo(static_cast<QObject*>(justShown));
        if (shownInfo && shownInfo->ignoreRaiseAllAction())
        {
            return;
        }
    }

    // Several message dialogs can be open at once (see showMessageDialog). The newest one is
    // the modal that blocks the others, so it is the one to keep on top. Dialogs are appended
    // as they are shown, hence the reverse search.
    const QString classType = className<QmlMessageDialogWrapper>();
    auto newest = std::find_if(mOpenedDialogs.crbegin(),
                               mOpenedDialogs.crend(),
                               [&classType](const std::shared_ptr<DialogInfoBase>& dialogInfo)
                               {
                                   return dialogInfo->getDialogClass() == classType;
                               });
    auto info = newest != mOpenedDialogs.crend() ?
                    std::dynamic_pointer_cast<DialogInfo<QmlMessageDialogWrapper>>(*newest) :
                    nullptr;
    if (!info)
    {
        return;
    }

    // The isVisible() guard skips a ShowWhenCreated dialog whose window has not
    // mapped yet (requestActivate() on a hidden window warns): such a dialog
    // needs no help anyway, since it shows (and self-raises, see
    // QmlDialog::placeAndRaise) after the window that was just shown.
    //
    // Wayland ignores the restacking: raise() is a no-op once a top-level is mapped,
    // and setTransientParent() never reaches the compositor. Racing callers must
    // hold their own window back instead — see
    // QmlDialogManager::runUnblockedByMessageDialog(). Activation does reach the
    // compositor (xdg-activation), and spends the single-use token a tray action
    // carries, hence activate = false for callers that need it for another window.
    QWidget* messageDialog = info->getDialog();
    if (messageDialog && messageDialog != justShown && info->isVisible())
    {
        info->raise(true, activate);
    }
}

QList<QPointer<QWidget>> DialogOpener::getAllOpenedDialogs()
{
    QList<QPointer<QWidget>> dialogs;

    foreach (const auto& dialogInfo, mOpenedDialogs)
    {
        auto dialogPtr = std::static_pointer_cast<DialogInfo<QWidget>>(dialogInfo);
        if (dialogPtr)
        {
            auto dialog = dialogPtr->getDialog();
            if (dialog)
            {
                dialogs.append(dialog);
            }
        }
    }

    return dialogs;
}

void DialogOpener::refreshOtherQmlWindows(QWindow* excludedWindow)
{
    const auto dialogs = getAllOpenedDialogs();
    for (const auto& dialog: dialogs)
    {
        // Only QML dialogs: their visible window is the inner QQuickWindow.
        auto* wrapper = qobject_cast<QmlDialogWrapperBase*>(dialog.data());
        if (!wrapper)
        {
            continue;
        }

        QQuickWindow* quickWindow = wrapper->getQmlWindow();
        if (!quickWindow || quickWindow == excludedWindow || !quickWindow->isVisible())
        {
            continue;
        }

        // Repaint now (covers the excluded window being hidden) and once
        // more on the next event loop iteration (covers the destruction
        // of its native surface, which happens after this call).
        quickWindow->update();
        QTimer::singleShot(0,
                           quickWindow,
                           [quickWindow]()
                           {
                               quickWindow->update();
                           });
    }
}
