#ifndef DIALOGOPENER_H
#define DIALOGOPENER_H

#include "megaapi.h"
#include "Platform.h"
#include "QmlDialogWrapperUtilities.h"
#include "SingleWindowHost.h"
#include "TokenParserWidgetManager.h"

#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QMap>
#include <QMessageBox>
#include <QPointer>
#include <QQueue>
#include <QRect>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <functional>
#include <memory>

// Needed to store a QPointer<QWidget> in a dynamic property (QVariant) so the
// visual-parent reference nulls automatically when the parent is destroyed.
Q_DECLARE_METATYPE(QPointer<QWidget>)
Q_DECLARE_METATYPE(QPointer<QWindow>)

template<typename T>
class QmlDialogWrapper;

class MessageDialogComponent;
class MessageDialogData;

class DialogBlocker : public QDialog
{
    Q_OBJECT

public:
    DialogBlocker(QWidget* parent);
    ~DialogBlocker();
};

// Activation for plain QWidget dialogs. Qt6 activates via xdg-activation on
// Wayland, so this can call activateWindow() unconditionally. QmlDialogWrapper
// does the same internally (see QmlDialogWrapperBase::activateWindow()), so
// callers must skip this helper for QML dialogs and let the wrapper's own
// override run.
inline void activateWidgetWaylandSafe(QWidget* widget)
{
    if (!widget)
    {
        return;
    }

    widget->activateWindow();
}

class DialogOpener
{
private:
    class DialogInfoBase
    {
    public:
        DialogInfoBase() = default;
        virtual ~DialogInfoBase() = default;

        QString getDialogClass() const {return mDialogClass;}
        void setDialogClass(const QString &newDialogClass) {mDialogClass = newDialogClass;}

        virtual bool sameDialog(QObject* check) const = 0;
        virtual void raise(bool raiseIfMinimized = false, bool activate = true) = 0;
        virtual void show() = 0;
        virtual void close() = 0;
        virtual bool isVisible() = 0;
        virtual bool isActive() = 0;
        virtual bool isParent(QObject* parent) = 0;
        virtual bool ownsWindow(QWindow* window) const = 0;
        virtual QWindow* windowHandle() const = 0;
        virtual QRect frameGeometry() const = 0;
        virtual void applyCurrentTheme() = 0;

        bool ignoreCloseAllAction() const {return mIgnoreCloseAllAction;}
        void setIgnoreCloseAllAction(bool newIgnoreCloseAllAction){mIgnoreCloseAllAction = newIgnoreCloseAllAction;}

        bool ignoreRaiseAllAction() const {return mIgnoreRaiseAllAction;}
        void setIgnoreRaiseAllAction(bool newIgnoreRaiseAllAction){mIgnoreRaiseAllAction = newIgnoreRaiseAllAction;}

    protected:
        QString mDialogClass;
        bool mIgnoreCloseAllAction = false;
        bool mIgnoreRaiseAllAction = false;
    };

    template <class DialogType>
    class DialogInfo : public DialogInfoBase
    {
    public:
        QPointer<DialogType> getDialog() const { return mDialog;}
        void setDialog(QPointer<DialogType> newDialog)
        {
            mDialog = newDialog;
        }

        bool sameDialog(QObject* check) const override
        {
            return mDialog == check;
        }

        void raise(bool raiseIfMinimized = false, bool activate = true) override
        {
            if(raiseIfMinimized && mDialog->isMinimized())
            {
                mDialog->showNormal();
            }

            if(!mDialog->isMinimized())
            {
                mDialog->raise();
                if (!activate)
                {
                    return;
                }

                if (QmlDialogWrapperUtilities::isQML(mDialog->windowHandle()))
                {
                    // QmlDialogWrapper::activateWindow() is already Wayland-safe.
                    mDialog->activateWindow();
                }
                else
                {
                    activateWidgetWaylandSafe(mDialog.data());
                }
            }
        }

        void show() override
        {
            // Qt6 activates via xdg-activation on Wayland, so
            // setWindowState(WindowActive) works unconditionally here.
            mDialog->setWindowState(Qt::WindowActive);
        }

        bool isVisible() override
        {
            return mDialog->isVisible();
        }

        bool isActive() override
        {
            return mDialog->isActiveWindow();
        }
        void close() override
        {
            Platform::getInstance()->closeFileFolderSelectors(mDialog);
            mDialog->close();
        }

        void clear()
        {
            mDialogClass.clear();
            DialogOpener::removeDialog<DialogType>(mDialog);
        }

        bool isParent(QObject* parent) override
        {
            return mDialog->parent() == parent;
        }

        bool ownsWindow(QWindow* window) const override
        {
            return mDialog && mDialog->windowHandle() == window;
        }

        QWindow* windowHandle() const override
        {
            return mDialog ? mDialog->windowHandle() : nullptr;
        }

        QRect frameGeometry() const override
        {
            return mDialog->frameGeometry();
        }

        bool operator==(const DialogInfo &info)
        {
            return (info.mDialog == mDialog);
        }

        void applyCurrentTheme() override
        {
            Platform::getInstance()->applyCurrentThemeOnCurrentDialogFrame(mDialog->windowHandle());
        }

    private:
        QPointer<DialogType> mDialog;
    };

    struct GeometryInfo
    {
        bool maximized = false;
        QRect geometry;
        bool isEmpty() const {return geometry.isEmpty();}
    };

    static constexpr const char* PARENT_GEOMETRY_PROPERTY = "ParentGeometry";
    static constexpr const char* VISUAL_PARENT_PROPERTY = "VisualParent";
    static constexpr const char* VISUAL_PARENT_WINDOW_PROPERTY = "VisualParentWindow";

public:
    static QPoint initialDialogPosition(const QSize& dialogSize)
    {
        return Platform::getInstance()->initialDialogPosition(dialogSize);
    }

    static QPoint initialDialogPosition(const QSize& dialogSize, const QRect& parentGeometry)
    {
        return Platform::getInstance()->initialDialogPosition(dialogSize, parentGeometry);
    }

    // Remembers, on a dialog, the geometry of the window it should be centered
    // on. Stored as a dynamic property so it works for any dialog type (QML
    // wrappers and plain QWidget/QDialog alike) and, crucially, lets a dialog be
    // centered on a window WITHOUT making that window its Qt parent (which would
    // couple modality and lifetime). Read back when positioning the dialog.
    // For plain QWidget dialogs, prefer setVisualParent() instead — it derives
    // the geometry live and also supplies the QWindow* needed on Wayland.
    static void setParentGeometry(QObject* dialog, const QRect& parentGeometry)
    {
        if (dialog)
        {
            dialog->setProperty(PARENT_GEOMETRY_PROPERTY, parentGeometry);
        }
    }

    static QRect getParentGeometry(const QObject* dialog)
    {
        if (!dialog)
        {
            return QRect();
        }

        const auto value(dialog->property(PARENT_GEOMETRY_PROPERTY));
        return value.isValid() ? value.toRect() : QRect();
    }

    // Stores the visual parent widget so showDialogImpl() can derive both the
    // centering geometry and (on Wayland) the transient-parent window handle
    // from a single source — without adding Wayland-specific storage.
    // Use this instead of setParentGeometry() whenever a QWidget* is available.
    static void setVisualParent(QObject* dialog, QWidget* parentWidget)
    {
        if (dialog && parentWidget)
        {
            // Stored as a QPointer so it nulls automatically if the parent window
            // is destroyed before the dialog is shown. The dialog is deliberately
            // NOT Qt-parented to the visual parent (see setParentGeometry's note on
            // decoupling lifetime), so their lifetimes are independent; a raw
            // pointer would dangle and crash getVisualParent()/showDialogImpl().
            dialog->setProperty(VISUAL_PARENT_PROPERTY,
                                QVariant::fromValue(QPointer<QWidget>(parentWidget->window())));
        }
    }

    // Same purpose as setVisualParent(), for a parent that is a plain QWindow (e.g. the
    // QQuickWindow of a QML dialog) and not a QWidget. On Wayland, a widget dialog opened from
    // a QML dialog without a transient parent is mapped by the compositor (niri, sway...) as an
    // unrelated top-level and can be stacked BELOW the QML dialog, which is then in front of it
    // and blocks it. With the transient parent set, it is always stacked above its parent.
    static void setVisualParentWindow(QObject* dialog, QWindow* parentWindow)
    {
        if (dialog && parentWindow)
        {
            dialog->setProperty(VISUAL_PARENT_WINDOW_PROPERTY,
                                QVariant::fromValue(QPointer<QWindow>(parentWindow)));
        }
    }

    static QWindow* getVisualParentWindow(const QObject* dialog)
    {
        if (!dialog)
        {
            return nullptr;
        }
        return dialog->property(VISUAL_PARENT_WINDOW_PROPERTY).value<QPointer<QWindow>>().data();
    }

    static QWidget* getVisualParent(const QObject* dialog)
    {
        if (!dialog)
        {
            return nullptr;
        }
        return dialog->property(VISUAL_PARENT_PROPERTY).value<QPointer<QWidget>>().data();
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> findDialog()
    {
        auto classType = className<DialogType>();

        auto finder = [classType](const std::shared_ptr<DialogInfoBase>& dialogInfo) {
            return (dialogInfo->getDialogClass() == classType);
        };

        auto itOccurence = std::find_if(mOpenedDialogs.begin(), mOpenedDialogs.end(), finder);
        if (itOccurence != mOpenedDialogs.end())
        {
            return std::dynamic_pointer_cast<DialogInfo<DialogType>>(*itOccurence);
        }

        return nullptr;
    }

    template <class DialogType>
    static void removeDialogByClass()
    {
        auto dialogInfo = findDialog<DialogType>();
        if(dialogInfo)
        {
            auto dialogInfoByType = std::dynamic_pointer_cast<DialogInfo<DialogType>>(dialogInfo);
            if(dialogInfoByType)
            {
                removeDialog(dialogInfoByType->getDialog());
            }
        }
    }

    typedef QmlDialogWrapper<MessageDialogComponent> QmlMessageDialogWrapper;
    static void showMessageDialog(QPointer<QmlMessageDialogWrapper> wrapper,
                                  QPointer<MessageDialogData> msgInfo);

    // An open message dialog is application-modal (see showMessageDialog): it
    // blocks input to every other window, so it must never end up buried under
    // a window shown or raised after it. That happened on Windows/Linux when
    // the onboarding/login window opened right after a forced ESID logout
    // (macOS is immune: AppKit's modal session enforces the stacking natively).
    // Re-raises the newest open message dialog, if any. justShown: the dialog that
    // triggered the call, skipped so the message dialog is not re-raised over
    // itself. activate = false only restacks it (see raiseAllDialogs()). The
    // restacking has no effect on Wayland — see the implementation.
    static void keepMessageDialogOnTop(QWidget* justShown = nullptr, bool activate = true);

    // To be called when a request comes from outside the app on behalf of the user (e.g. from
    // the webclient): another app owns the foreground then, and the dialogs opened shortly
    // after are allowed to take it (Windows only, see bringToForeground()). Dialogs the app
    // opens on its own never take the foreground from another app.
    static void allowForegroundRaise();

    template <class ParentType>
    static void closeDialogsByParentClass()
    {
        auto parentDialog = findDialog<ParentType>();
        if(parentDialog)
        {
            Platform::getInstance()->closeFileFolderSelectors(parentDialog->getDialog());

            foreach(auto dialogInfo, mOpenedDialogs)
            {
                if(dialogInfo->isParent(parentDialog->getDialog()))
                {
                    dialogInfo->close();
                }
            }
        }
    }

    template<class DialogType>
    static void closeDialogsByClass()
    {
        auto dialog = findDialog<DialogType>();
        if (dialog)
        {
            dialog->close();
            qApp->processEvents(QEventLoop::ExcludeUserInputEvents);
        }
    }

    template <class DialogType, class ParentType>
    static void setParent(QPointer<DialogType> dialog, bool whenParentIsActivated)
    {
        auto parentDialog = findDialog<ParentType>();
        if(parentDialog && ((whenParentIsActivated && parentDialog->getDialog()->isActiveWindow())
                            || (!whenParentIsActivated && !parentDialog->getDialog()->isMinimized())))
        {
            closeDialogsByParentClass<ParentType>();

            parentDialog->raise(true);
            dialog->setParent(parentDialog->getDialog(), dialog->windowFlags());
        }
    }

    template <class DialogType, class ParentType>
    static void showDialog(QPointer<DialogType> dialog, bool whenParentIsActivated, std::function<void()> func)
    {
        if(dialog)
        {
            setParent<DialogType, ParentType>(dialog,whenParentIsActivated);
            showDialog<DialogType>(dialog, func);
        }
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> showDialog(QPointer<DialogType> dialog, std::function<void()> func)
    {
        if(dialog)
        {
            dialog->connect(dialog.data(), &DialogType::finished, [func, dialog](){
                removeDialog(dialog);
                if(func)
                {
                    func();
                }
            });
            return showDialogImpl(dialog);
        }
        return nullptr;
    }

    template <class DialogType, class ParentType, class CallbackClass>
    static std::shared_ptr<DialogInfo<DialogType>> showDialog(QPointer<DialogType> dialog, bool whenParentIsActivated, CallbackClass* caller, void(CallbackClass::*func)(QPointer<DialogType>))
    {
        if(dialog)
        {
            setParent<DialogType, ParentType>(dialog, whenParentIsActivated);

            dialog->connect(dialog.data(), &DialogType::finished, [dialog, caller, func](){
                removeDialog(dialog);
                if(caller && func)
                {
                    (caller->*func)(dialog);
                }
            });

            return showDialogImpl(dialog);
        }
        return nullptr;
    }

    template <class DialogType, class CallbackClass>
    static std::shared_ptr<DialogInfo<DialogType>> showDialog(QPointer<DialogType> dialog, CallbackClass* caller, void(CallbackClass::*func)(QPointer<DialogType>))
    {
        if(dialog)
        {
            dialog->connect(dialog.data(), &DialogType::finished, [dialog, caller, func](){
                if(caller && func)
                {
                    (caller->*func)(dialog);
                }
                removeDialog(dialog);
            });

            return showDialogImpl(dialog);
        }
        return nullptr;
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> showNonModalDialog(QPointer<DialogType> dialog)
    {
        if(dialog)
        {
            removeWhenClose(dialog);
            dialog->setModal(false);
            return showDialogImpl(dialog, false);
        }
        return nullptr;
    }

    template <class DialogType>
    static void showGeometryRetainerDialog(QPointer<DialogType> dialog)
    {
        if(dialog)
        {
            removeWhenClose(dialog);
            showDialogImpl(dialog, false);
            auto classType = className<DialogType>();
            mSavedGeometries.insert(classType, GeometryInfo());
        }
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> showDialog(QPointer<DialogType> dialog)
    {
        std::shared_ptr<DialogInfo<DialogType>> ret = nullptr;
        if(dialog)
        {
            removeWhenClose(dialog);
            ret = showDialogImpl(dialog);
        }
        return ret;
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> addDialog(QPointer<DialogType> dialog)
    {
        std::shared_ptr<DialogInfo<DialogType>> ret = nullptr;

        if(dialog)
        {
            QString classType = className<DialogType>();
            auto info = findSiblingDialogInfo<DialogType>(classType);

            if(!info)
            {
                info = std::make_shared<DialogInfo<DialogType>>();
                info->setDialog(dialog);
                info->setDialogClass(classType);
                mOpenedDialogs.append(info);
                initDialog(dialog);
                removeWhenClose(dialog);
            }
            ret = info;
        }
        return ret;
    }

    template <class DialogType>
    static void removeDialog(QPointer<DialogType> dialog)
    {
        if(dialog)
        {
            auto classType = className<DialogType>();
            if(mSavedGeometries.contains(classType))
            {
                GeometryInfo info;
                info.maximized = dialog->isMaximized();
                info.geometry = dialog->geometry();
                mSavedGeometries.insert(classType, info);
            }

            if(dialog->parent())
            {
                activateWidgetWaylandSafe(dialog->parentWidget());
            }

            // End any attached transient child (e.g. macOS sheet) while this
            // dialog's native window is still alive, to avoid an orphaned sheet
            // crashing on its own teardown.
            detachTransientChildren(dialog->windowHandle());

            dialog->deleteLater();
        }
    }

    // activate = false only restacks the dialogs. On Wayland each activation needs its own
    // xdg-activation token, so callers that must give focus to another window (e.g. the
    // InfoDialog after a tray click) pass false to avoid consuming the token here.
    static void raiseAllDialogs(bool activate = true)
    {
        bool anyRaised = false;
        foreach(auto dialogInfo, mOpenedDialogs)
        {
            if(!dialogInfo->ignoreRaiseAllAction())
            {
                dialogInfo->raise(false, activate);
                anyRaised = true;
            }
        }

        // The loop raises in insertion order, which can leave the
        // application-modal message dialog under a newer window.
        keepMessageDialogOnTop(nullptr, activate);

        if(anyRaised)
        {
            qApp->processEvents();
        }
    }

    static void closeAllDialogs()
    {
        foreach(auto dialogInfo, mOpenedDialogs)
        {
            if(!dialogInfo->ignoreCloseAllAction())
            {
                dialogInfo->close();
            }
        }
    }

    static void currentThemeChanged()
    {
        foreach(auto dialogInfo, mOpenedDialogs)
        {
            dialogInfo->applyCurrentTheme();
        }
    }

    static bool anyVisibleAndActiveDialogs()
    {
        return std::any_of(mOpenedDialogs.begin(),
                           mOpenedDialogs.end(),
                           [](std::shared_ptr<DialogInfoBase> dialogInfo)
                           {
                               return dialogInfo->isVisible() && dialogInfo->isActive();
                           });
    }

    static bool isAnyDialogVisible()
    {
        return std::any_of(mOpenedDialogs.begin(),
                           mOpenedDialogs.end(),
                           [](std::shared_ptr<DialogInfoBase> dialogInfo)
                           {
                               return dialogInfo->isVisible();
                           });
    }

    static QList<QPointer<QWidget>> getAllOpenedDialogs();

    // When a QQuickWindow is closed or destroyed while other QML windows are
    // visible, the remaining windows can stay blank until the next input
    // event forces a frame (reproduced on macOS with both Qt5 and Qt6).
    // Schedule an update on the opened QML dialogs so they repaint
    // immediately.
    static void refreshOtherQmlWindows(QWindow* excludedWindow = nullptr);

private:
    static QList<std::shared_ptr<DialogInfoBase>> mOpenedDialogs;
    static QQueue<std::shared_ptr<DialogInfoBase>> mDialogsQueue;
    static QMap<QString, GeometryInfo> mSavedGeometries;
    static QElapsedTimer mForegroundRaiseAllowed;

#ifdef Q_OS_WINDOWS
    // True if a dialog being opened may be forced to the foreground: the app already owns the
    // foreground (the user is interacting with it), or allowForegroundRaise() was called
    // recently.
    static bool canTakeForeground();
#endif

    // Before a dialog's window is destroyed or recreated, end any transient
    // child windows (e.g. macOS sheets) while this parent is still alive.
    // A WindowModal QML dialog attached as a macOS sheet keeps a transient-parent
    // link to this window; if the parent goes away first, Qt silently nulls the
    // link but the native NSWindow stays a sheet, so the child's later teardown
    // calls endSheet on a null parent (QCocoaWindow::setVisible) and crashes.
    // Hiding the child now ends the sheet cleanly; clearing the link drops the
    // dangling reference.
    static void detachTransientChildren(QWindow* parentWindow)
    {
        if (!parentWindow)
        {
            return;
        }

        const auto windows = QGuiApplication::topLevelWindows();
        for (QWindow* window: windows)
        {
            if (window == parentWindow || window->transientParent() != parentWindow)
            {
                continue;
            }

            // A transient child backed by a dialog tracked in mOpenedDialogs
            // (e.g. a WindowModal child opened through DialogOpener) must be
            // closed through its dialog: finished() then drives the usual
            // cleanup (removeWhenClose -> deleteLater -> tracking removal) and
            // delivers any pending result callbacks. A bare hide would leave
            // it tracked forever, invisible but still "open". Closing also
            // ends a macOS sheet cleanly, so the crash this sweep prevents
            // stays prevented.
            const auto it = std::find_if(mOpenedDialogs.cbegin(),
                                         mOpenedDialogs.cend(),
                                         [window](const std::shared_ptr<DialogInfoBase>& info)
                                         {
                                             return info->ownsWindow(window);
                                         });
            if (it != mOpenedDialogs.cend())
            {
                // Keep the info alive across close(); the call can trigger
                // cleanup of this very list entry.
                const auto childInfo = *it;
                childInfo->close();
                continue;
            }

            // A child with no native window has nothing to orphan; detaching it only
            // breaks the parenting of QML-declared windows shown later (Add/Edit exclusion).
            if (!window->handle())
            {
                continue;
            }

            window->setVisible(false);
            window->setTransientParent(nullptr);
        }
    }

    template <class DialogType>
    static void removeWhenClose(QPointer<DialogType> dialog)
    {
        dialog->connect(dialog.data(), &DialogType::finished, [dialog]()
        {
            removeDialog(dialog);
        });
    }

    // Single-window mode: register the dialog as usual, then embed it as a page of the
    // SingleWindowHost instead of showing it as its own top-level window.
    template<class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>>
        showDialogInSingleWindow(QPointer<DialogType> dialog,
                                 const QString& classType,
                                 std::shared_ptr<DialogInfo<DialogType>> info,
                                 bool isQML,
                                 bool removeSiblings)
    {
        if (info && info->getDialog() != dialog)
        {
            if (removeSiblings)
            {
                removeDialog(info->getDialog());
                info->setDialog(dialog);
                info->setDialogClass(classType);
                initDialog(dialog);
            }
            else
            {
                info = nullptr;
            }
        }

        if (!info)
        {
            info = std::make_shared<DialogInfo<DialogType>>();
            info->setDialog(dialog);
            info->setDialogClass(classType);
            mOpenedDialogs.append(info);
            initDialog(dialog);
        }

        if (!dialog)
        {
            return nullptr;
        }

        if (!isQML)
        {
            TokenParserWidgetManager::instance()->applyCurrentTheme(dialog);
        }

        SingleWindowHost::instance()->present(dialog, isQML ? dialog->windowHandle() : nullptr);
        return info;
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> showDialogImpl(QPointer<DialogType> dialog, bool changeWindowModality = true, bool removeSiblings = true)
    {
        if(dialog)
        {
            QString classType = className<DialogType>();
            auto info = findSiblingDialogInfo<DialogType>(classType);

            bool isQML(QmlDialogWrapperUtilities::isQML(dialog->windowHandle()));

            if (SingleWindowHost::isEnabled())
            {
                return showDialogInSingleWindow(dialog, classType, info, isQML, removeSiblings);
            }

            bool ignoreGeometry(isQML && QmlDialogWrapperUtilities::isShowWhenCreated(dialog));
            QRect geometry;
            QByteArray siblingGeometryState;

            // A registered QML sibling whose inner window was already destroyed
            // (wrapper "zombie", see the connect to mWindow's destroyed in
            // QmlDialogWrapper) must not be reused: reading its flags/geometry
            // would act on the dead window. Drop it and register this dialog
            // through the fresh path instead.
            if (info && isQML)
            {
                auto sibling = info->getDialog();
                if (!sibling || !QmlDialogWrapperUtilities::isQML(sibling->windowHandle()))
                {
                    if (sibling && sibling != dialog)
                    {
                        removeDialog(sibling);
                    }
                    mOpenedDialogs.removeOne(info);
                    info = nullptr;
                }
            }

            if(info)
            {
                if(removeSiblings && info->getDialog() != dialog)
                {
                    siblingGeometryState = info->getDialog()->saveGeometry();
                    dialog->setWindowFlags(info->getDialog()->windowFlags());
                    removeDialog(info->getDialog());
                    info->setDialog(dialog);
                    info->setDialogClass(classType);

                    initDialog(dialog);
                }
                else if (info->getDialog() == dialog)
                {
                    ignoreGeometry = true;
                }
                else
                {
                    // Siblings are kept (stacked message dialogs): track this dialog on its
                    // own, or the code below would raise the sibling instead, and this one
                    // could not be found, raised or closed later.
                    info = nullptr;
                }
            }

            if (!info)
            {
                info = std::make_shared<DialogInfo<DialogType>>();
                info->setDialog(dialog);
                info->setDialogClass(classType);
                mOpenedDialogs.append(info);

                initDialog(dialog);
            }

            if (!dialog)
            {
                ::mega::MegaApi::log(
                    ::mega::MegaApi::LOG_LEVEL_ERROR,
                    QString::fromUtf8("DialogOpener: Dialog %1 removed while being opened.")
                        .arg(classType)
                        .toUtf8()
                        .constData());

                return nullptr;
            }

            if (!isQML)
            {
                TokenParserWidgetManager::instance()->applyCurrentTheme(dialog);
            }

            // setParent() below can recreate the native window; detach attached
            // transient children first so they don't end up orphaned sheets.
            detachTransientChildren(dialog->windowHandle());

            // Use to reload the widget stylesheet. Without this line, the new stylesheet is not
            // correctly applied.
            dialog->setParent(dialog->parentWidget(), dialog->windowFlags());

            if (dialog->parent() && changeWindowModality)
            {
                dialog->setWindowModality(Qt::WindowModal);
            }

            // Wayland: stack a widget dialog above the (QML) window it was opened from.
            // Done after setParent() above, which can recreate the native window and
            // drop the transient parent, and before show().
            if (!isQML && Platform::getInstance()->isWayland())
            {
                if (QWindow* visualParentWindow = getVisualParentWindow(dialog))
                {
                    dialog->winId(); // force native window creation
                    if (QWindow* handle = dialog->windowHandle())
                    {
                        if (handle != visualParentWindow)
                        {
                            handle->setTransientParent(visualParentWindow);
                            handle->setModality(Qt::WindowModal);
                        }
                    }
                }
            }

            // For QML dialog wrappers, the setParent() above can recreate the
            // native handle and drop the inner QQuickWindow's transient parent
            // binding. Re-bind it via the public slot.
            if (isQML && dialog && dialog->parent())
            {
                QMetaObject::invokeMethod(dialog, "attachQmlToParentWindow", Qt::DirectConnection);
            }

            if (ignoreGeometry)
            {
                dialog->show();
            }
            else
            {
                QRect parentGeo;
                QWindow* visualParentWindow = nullptr;
                // Prefer a stored visual parent (setVisualParent): derives the
                // centering geometry live and — for non-QML dialogs on Wayland —
                // also supplies the transient-parent window handle so the
                // compositor can centre the dialog itself.
                // Falls back to an explicit QRect (setParentGeometry, used by the
                // QML→QML path where only a QQuickWindow* is available) or the
                // Qt parent's top-level frame. Geometry-retaining dialogs
                // (NodeSelector, TransferManager, StalledIssuesDialog) have none
                // of the above and keep restoring their saved geometry.
                if (QWidget* visualParent = getVisualParent(dialog))
                {
                    parentGeo = visualParent->frameGeometry();
                    if (!isQML)
                    {
                        visualParentWindow = visualParent->windowHandle();
                    }
                }
                else if (isQML)
                {
                    parentGeo = getParentGeometry(dialog);
                }
                else
                {
                    // Non-QML without visual parent
                    parentGeo = getParentGeometry(dialog);
                    if (!parentGeo.isValid())
                    {
                        if (QWidget* parentWidget = dialog->parentWidget())
                        {
                            parentGeo = parentWidget->window()->frameGeometry();
                        }
                    }
                }

                if (parentGeo.isValid())
                {
                    QWindow* qmlWindow = isQML ? dialog->windowHandle() : nullptr;
                    if (qmlWindow)
                    {
                        // QML dialogs: the visible window is the inner QQuickWindow,
                        // not the wrapper QWidget. Moving the wrapper mis-converts
                        // the coordinates on high-DPI secondary monitors (the wrapper
                        // and the QML window can be bound to different screens/DPR, so
                        // the logical->native conversion lands the window off-screen).
                        // Position the QML window directly, binding it to the target
                        // screen first so the conversion uses the right DPI.
                        const QPoint targetPos =
                            initialDialogPosition(qmlWindow->size(), parentGeo);
                        QmlDialogWrapperUtilities::bindToScreenForPositioning(qmlWindow,
                                                                              parentGeo.center(),
                                                                              targetPos);
                        qmlWindow->setFramePosition(targetPos);
                        dialog->show();
                    }
                    else
                    {
                        Platform::getInstance()->moveDialog(
                            dialog,
                            initialDialogPosition(dialog->geometry().size(), parentGeo),
                            visualParentWindow);
                        dialog->show();
                    }
                }
                else
                {
                    auto savedGeo = mSavedGeometries.value(classType, GeometryInfo());
                    if (!savedGeo.isEmpty())
                    {
                        geometry = savedGeo.geometry;
                    }

                    if (!dialog->isVisible())
                    {
                        if (!siblingGeometryState.isEmpty())
                        {
                            // Reopening over a still-open sibling: restoreGeometry
                            // round-trips the frame position exactly on every platform,
                            // avoiding the upward drift that setGeometry() causes on macOS.
                            dialog->restoreGeometry(siblingGeometryState);
                            dialog->show();
                        }
                        else if (geometry.isValid())
                        {
                            // First time this is used
                            if (savedGeo.maximized)
                            {
                                dialog->showMaximized();
                            }
                            else
                            {
                                dialog->setGeometry(geometry);
                                dialog->show();
                            }
                        }
                        else
                        {
                            // The whole window, frame included, is centered: for widget
                            // dialogs, the native window is created first so that the
                            // frame margins are known. Only on Windows: on X11 and Wayland,
                            // they are known once the window is shown (0 before), and the
                            // content is centered instead.
                            QMargins frameMargins;
                            if (!isQML)
                            {
                                dialog->winId();
                                if (QWindow* window = dialog->windowHandle())
                                {
                                    frameMargins = window->frameMargins();
                                }
                            }
                            const auto size(dialog->geometry().size());
                            const auto framePos(initialDialogPosition(size.grownBy(frameMargins)));
                            dialog->setGeometry(
                                QRect(framePos + QPoint(frameMargins.left(), frameMargins.top()),
                                      size));
                            dialog->show();
                        }
                    }
                }
            }

#ifdef Q_OS_WINDOWS
            bringToForeground(dialog);
#endif

            if (dialog->parent())
            {
                auto parentInfo = findDialogInfo(dialog->parent());
                if (parentInfo)
                {
                    parentInfo->raise(true);
                }
            }

            info->raise(true);

            keepMessageDialogOnTop(dialog);

            // A QML dialog shown through the "ignoreGeometry" path (registered via
            // addDialog() before showDialog(), e.g. the guest dialog) never has a
            // geometry committed, so its freshly created QQuickWindow can stay at
            // its initial 1x1 size (the QML-declared width/height are not flushed
            // to the native window until a geometry is set). Make sure the window
            // is never shown smaller than its own minimum size.
            if (isQML && (dialog->geometry().width() < dialog->minimumWidth() ||
                          dialog->geometry().height() < dialog->minimumHeight()))
            {
                dialog->resize(dialog->minimumWidth(), dialog->minimumHeight());
            }

            Platform::getInstance()->applyCurrentThemeOnCurrentDialogFrame(dialog->windowHandle());

            return info;
        }

        return nullptr;
    }

#ifdef Q_OS_WINDOWS
    // Windows lets only the foreground process activate its windows: a dialog requested while
    // another app is in front (e.g. Add sync from the webclient) opens behind it, and only its
    // taskbar button flashes. Qt6 forces the activation (AlwaysActivateWindow, see
    // PlatformImplementation::initialize()) only while it considers the app inactive, which is
    // no longer the case once one of our windows was activated without becoming the foreground
    // window. Bring the dialog to the foreground explicitly, which also lets the activations
    // that follow in showDialogImpl() through. Only for dialogs requested by the user (see
    // canTakeForeground()): the ones the app opens on its own must not take the keyboard focus
    // from the app the user is working in.
    template<class DialogType>
    static void bringToForeground(QPointer<DialogType> dialog)
    {
        QPointer<QWindow> window = dialog->windowHandle();
        if (!window || !canTakeForeground())
        {
            return;
        }

        // The parent first, or it stays behind the other app when the dialog is shown later
        // (see below): the activations done by showDialogImpl() cannot bring it to the front.
        if (QWidget* parent = dialog->parentWidget())
        {
            const auto parentInfo = findDialogInfo(static_cast<QObject*>(parent));
            QWindow* parentWindow =
                parentInfo ? parentInfo->windowHandle() : parent->window()->windowHandle();
            if (parentWindow && parentWindow != window && parentWindow->isVisible() &&
                !(parentWindow->windowStates() & Qt::WindowMinimized))
            {
                Platform::getInstance()->raiseToForeground(parentWindow);
            }
        }

        if (window->isVisible())
        {
            // Still transparent: the QML dialog is being laid out, and comes to the foreground
            // by itself once ready (see QmlDialog::readyToBeShow()). Taking the keyboard focus
            // now would send the keystrokes to a window the user cannot see.
            if (window->opacity() > 0.0)
            {
                Platform::getInstance()->raiseToForeground(window.data());
            }
            return;
        }

        // QML dialogs are shown a few ms later on Windows (see QmlDialogWrapperBase::show()):
        // wait for it. A single connection is kept per window, however many times the dialog is
        // requested in the meantime.
        static const char* PENDING_RAISE = "pendingForegroundRaise";
        if (window->property(PENDING_RAISE).toBool())
        {
            return;
        }
        window->setProperty(PENDING_RAISE, true);

        QObject::connect(
            window.data(),
            &QWindow::visibleChanged,
            dialog.data(),
            [dialog, window](bool visible)
            {
                window->setProperty(PENDING_RAISE, QVariant());
                if (!visible)
                {
                    return;
                }

                // visibleChanged() is emitted before the native window is shown: raise it once
                // back in the event loop. The permission is checked again, as the dialog may be
                // shown long after it was requested.
                QTimer::singleShot(0,
                                   dialog.data(),
                                   [dialog, window]()
                                   {
                                       // Transparent: see the visible case above.
                                       if (!window || !window->isVisible() ||
                                           window->opacity() <= 0.0 || !canTakeForeground())
                                       {
                                           return;
                                       }

                                       Platform::getInstance()->raiseToForeground(window.data());
                                       // The dialog is now the active window: put an open
                                       // message dialog back on top, as keepMessageDialogOnTop()
                                       // already ran in showDialogImpl().
                                       keepMessageDialogOnTop(dialog);
                                   });
            },
            Qt::SingleShotConnection);
    }
#endif

    template <class DialogType>
    static void initDialog(QPointer<DialogType> dialog)
    {
        // Evaluated now: inside the destroyed lambda the QPointer is already
        // null, so the dialog type cannot be queried there.
        const bool isQML(QmlDialogWrapperUtilities::isQML(dialog->windowHandle()));

        if (isQML)
        {
            // Repaint the remaining QML windows when this one leaves the
            // screen: that is the moment their content can get invalidated
            // and stay blank until the next input event.
            QWindow* window = dialog->windowHandle();
            QObject::connect(window,
                             &QWindow::visibleChanged,
                             window,
                             [window](bool visible)
                             {
                                 if (!visible)
                                 {
                                     refreshOtherQmlWindows(window);
                                 }
                             });
        }

        dialog->connect(dialog.data(),
                        &QObject::destroyed,
                        [dialog, isQML]()
                        {
                            auto info = findDialogInfo<DialogType>(dialog);
                            if (info)
                            {
                                mOpenedDialogs.removeOne(info);
                            }

                            if (isQML)
                            {
                                // The wrapper's inner QQuickWindow is deleted right after
                                // this (deleteLater from the wrapper's destructor): refresh
                                // the remaining QML dialogs so they repaint. No window to
                                // exclude; this dialog's entry was just removed.
                                refreshOtherQmlWindows();
                            }
                        });
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> findDialogInfo(QPointer<DialogType> dialog)
    {
        auto finder = [dialog](const std::shared_ptr<DialogInfoBase> dialogInfo) {
            auto dialogInfoByType = std::dynamic_pointer_cast<DialogInfo<DialogType>>(dialogInfo);

            return (dialogInfoByType && dialogInfoByType->getDialog() == dialog);
        };

        auto itOccurence = std::find_if(mOpenedDialogs.begin(), mOpenedDialogs.end(), finder);
        if (itOccurence != mOpenedDialogs.end())
        {
            return std::dynamic_pointer_cast<DialogInfo<DialogType>>(*itOccurence);
        }

        return nullptr;
    }

    static std::shared_ptr<DialogInfoBase> findDialogInfo(QObject* dialog)
    {
        auto finder = [dialog](const std::shared_ptr<DialogInfoBase> dialogInfo)
        {
            return dialogInfo->sameDialog(dialog);
        };

        auto itOccurence = std::find_if(mOpenedDialogs.begin(), mOpenedDialogs.end(), finder);
        if (itOccurence != mOpenedDialogs.end())
        {
            return (*itOccurence);
        }

        return nullptr;
    }

    template <class DialogType>
    static std::shared_ptr<DialogInfo<DialogType>> findSiblingDialogInfo(const QString& classType)
    {
        auto finder = [classType](const std::shared_ptr<DialogInfoBase> dialogInfo) {
            auto dialogInfoByType = std::dynamic_pointer_cast<DialogInfo<DialogType>>(dialogInfo);

            if(dialogInfoByType && !dialogInfoByType->getDialogClass().isEmpty())
            {
                return (dialogInfoByType->getDialogClass()  == classType);
            }

            return false;
        };

        auto itOccurence = std::find_if(mOpenedDialogs.begin(), mOpenedDialogs.end(), finder);
        if (itOccurence != mOpenedDialogs.end())
        {
            return std::dynamic_pointer_cast<DialogInfo<DialogType>>(*itOccurence);
        }

        return nullptr;
    }

    template <class DialogType>
    static QString className()
    {
        return QString::fromUtf8(typeid(DialogType).name());
    }
};

#endif // DIALOGOPENER_H
