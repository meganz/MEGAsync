#include "GuestQmlDialog.h"

#include "Platform.h"

#include <QEvent>
#include <QTimer>

GuestQmlDialog::GuestQmlDialog(QWindow *parent)
    : QmlDialog(parent)
{
    // Qt::Tool keeps the frameless guest popup out of the taskbar (it is a tray
    // popup, not a top-level window) while remaining interactive, unlike Qt::Popup.
    // Set here in the constructor, before the native window exists, to avoid the
    // window recreation that setFlags() triggers once the HWND is created.
    setFlags(flags() | Qt::FramelessWindowHint | Qt::Tool);

    connect(this, &GuestQmlDialog::activeChanged, this, &GuestQmlDialog::onActiveChanged);
}

void GuestQmlDialog::onActiveChanged()
{
    const bool active = isActive();

    // Message dialogs are application-modal, so Qt blocks this window while one is open. A
    // deactivation that arrives while blocked is not a dismissal: the modal dialog took the
    // focus, either because the user is answering it or because the platform forwards to it
    // the focus this window receives (Windows). The popup is kept on screen, inert, until the
    // modal dialog is closed (see event()).
    if (!active && mBlockedByModalWindow)
    {
        return;
    }

    emit guestActiveChanged(active);
}

bool GuestQmlDialog::event(QEvent* event)
{
    if (event->type() == QEvent::WindowBlocked)
    {
        mBlockedByModalWindow = true;
    }
    else if (event->type() == QEvent::WindowUnblocked)
    {
        mBlockedByModalWindow = false;

        // Back to the usual behaviour: the popup hides itself unless it is the active window.
        // Queued, as the activation that follows the closing of the modal dialog may be for
        // this window.
        QTimer::singleShot(0,
                           this,
                           [this]()
                           {
                               if (isVisible() && !isActive() && !mBlockedByModalWindow)
                               {
                                   emit guestActiveChanged(false);
                               }
                           });
    }

    return QmlDialog::event(event);
}

bool GuestQmlDialog::isHiddenForLongTime() const
{
    // A visible popup (including one mid fade-out) must swallow the tray
    // click: that IS the toggle-close. The visibility check was removed in
    // SNC-6639 because the 1x1 "ghost" window stayed visible forever and
    // blocked re-shows; that root cause is now fixed by the minimum-size
    // fixup in DialogOpener::showDialogImpl, so the check is safe again.
    return !isVisible() && (QDateTime::currentMSecsSinceEpoch() - mLastHideTime) > 500;
}

void GuestQmlDialog::realocate()
{
    // Use the effective size: on the first show the native geometry can
    // still be 1x1 (the QML fixed size is not flushed yet, see SNC-6639),
    // which would offset the popup by its own width/height.
    QRect rect = geometry();
    rect.setSize(rect.size().expandedTo(QSize(minimumWidth(), minimumHeight())));

    int posx, posy;
    Platform::getInstance()->calculateInfoDialogCoordinates(rect, &posx, &posy);

    // Single native move: setX()+setY() are two separate moves and the
    // window can be presented in between (visible hop on Qt6).
    setPosition(posx, posy);
}

void GuestQmlDialog::showEvent(QShowEvent *event)
{
    realocate();
    QmlDialog::showEvent(event);

    emit initializePageFocus();
}

void GuestQmlDialog::hideEvent(QHideEvent *event)
{
    mLastHideTime = QDateTime::currentMSecsSinceEpoch();
    QmlDialog::hideEvent(event);

    emit hideRequested();
}
