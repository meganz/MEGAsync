#include "SingleWindowHost.h"

#include "QmlDialog.h"
#include "ThemeManager.h"

#include <QCloseEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QStackedLayout>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QQuickWindow>
#include <QWindow>

namespace
{
// Sizes above this are "unbounded" (QWIDGETSIZE_MAX / QWINDOWSIZE_MAX are 16777215).
constexpr int UNBOUNDED_SIZE = 100000;
const QSize DEFAULT_HOST_SIZE(740, 987);

bool hasFixedSize(const QSize& maximumSize)
{
    return maximumSize.width() < UNBOUNDED_SIZE && maximumSize.height() < UNBOUNDED_SIZE;
}

bool isDarkTheme()
{
    return ThemeManager::instance()->getCurrentColorScheme() == Preferences::ThemeAppeareance::DARK;
}

QColor windowBackground()
{
    return isDarkTheme() ? QColor(QLatin1String("#18191a")) : QColor(QLatin1String("#ffffff"));
}

QColor textColor()
{
    return isDarkTheme() ? QColor(QLatin1String("#f3f4f4")) : QColor(QLatin1String("#303233"));
}
}

bool SingleWindowHost::isEnabled()
{
    static const bool enabled = []()
    {
        const QByteArray value = qgetenv("MEGASYNC_SINGLE_WINDOW");
        if (value == "0")
        {
            return false;
        }
        if (value == "1")
        {
            return true;
        }
        return qEnvironmentVariableIsSet("NIRI_SOCKET");
    }();
    return enabled;
}

SingleWindowHost* SingleWindowHost::instance()
{
    static QPointer<SingleWindowHost> host;
    if (!host)
    {
        host = new SingleWindowHost();
    }
    return host;
}

SingleWindowHost::SingleWindowHost(QWidget* parent):
    QWidget(parent, Qt::Window),
    mStack(new QStackedLayout(this))
{
    setObjectName(QLatin1String("SingleWindowHost"));
    setWindowTitle(QLatin1String("MEGA"));
    setAttribute(Qt::WA_DeleteOnClose, false);
    mStack->setContentsMargins(0, 0, 0, 0);
    resize(DEFAULT_HOST_SIZE);

    applyTheme();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &SingleWindowHost::applyTheme);
}

void SingleWindowHost::applyTheme()
{
    const QString background = windowBackground().name();
    const QString text = textColor().name();
    setStyleSheet(QString::fromLatin1("#SingleWindowHost { background-color: %1; }"
                                      "#SingleWindowHeader { background-color: %1; }"
                                      "#SingleWindowHeader QLabel { color: %2; font-size: 14px; }"
                                      "#SingleWindowHeader QToolButton { color: %2; border: none;"
                                      " font-size: 16px; padding: 4px 8px; }"
                                      "#SingleWindowHeader QToolButton:hover { background-color:"
                                      " rgba(128, 128, 128, 60); border-radius: 6px; }")
                      .arg(background, text));

    // QML pages take the background of their own window, so the area around a
    // dialog smaller than the window matches it.
    for (const auto& entry: mPages)
    {
        updatePageBackground(entry);
    }
}

void SingleWindowHost::updatePageBackground(const Page& entry)
{
    if (!entry.page)
    {
        return;
    }

    QColor color = windowBackground();
    if (auto* quickWindow = qobject_cast<QQuickWindow*>(entry.window.data()))
    {
        if (quickWindow->color().alpha() == 255)
        {
            color = quickWindow->color();
        }
    }

    const QString style = QString::fromLatin1("#SingleWindowPage, #SingleWindowPage > #SingleWindowCenter,"
                                              " #SingleWindowPage > #SingleWindowHeader"
                                              " { background-color: %1; }")
                              .arg(color.name());
    entry.page->setStyleSheet(style);
}

void SingleWindowHost::setBasePage(QWidget* widget)
{
    if (!widget || contains(widget))
    {
        return;
    }

    const bool fixed = hasFixedSize(widget->maximumSize());
    widget->setParent(nullptr);
    // The base page has the header too: its close button hides the window (the app
    // keeps running in the tray, see closeTopPage()).
    QWidget* page = createPage(widget, QLatin1String("MEGA"), true, fixed);

    Page entry;
    entry.page = page;
    entry.dialog = widget;
    entry.isBase = true;
    mPages.prepend(entry);
    mStack->insertWidget(0, page);

    connect(widget,
            &QObject::destroyed,
            this,
            [this, page]()
            {
                removePage(page);
            });

    updateCurrentPage();
}

QWidget* SingleWindowHost::basePage() const
{
    for (const auto& entry: mPages)
    {
        if (entry.isBase)
        {
            return entry.dialog;
        }
    }
    return nullptr;
}

bool SingleWindowHost::isBasePageCurrent() const
{
    return mPages.isEmpty() || mPages.last().isBase;
}

bool SingleWindowHost::contains(const QWidget* dialog) const
{
    return indexOfDialog(dialog) >= 0;
}

int SingleWindowHost::indexOfDialog(const QObject* dialogOrWindow) const
{
    if (!dialogOrWindow)
    {
        return -1;
    }

    for (int i = 0; i < mPages.size(); ++i)
    {
        if (mPages.at(i).dialog == dialogOrWindow || mPages.at(i).window == dialogOrWindow)
        {
            return i;
        }
    }
    return -1;
}

void SingleWindowHost::present(QWidget* dialog, QWindow* qmlWindow)
{
    if (!dialog)
    {
        return;
    }

    // Already embedded (e.g. Settings opened again): bring its page to the top.
    const int existing = indexOfDialog(dialog);
    if (existing >= 0)
    {
        if (!mPages.at(existing).isBase)
        {
            mPages.move(existing, mPages.size() - 1);
        }
        updateCurrentPage();
        showHost();
        return;
    }

    Page entry;
    entry.dialog = dialog;

    if (qmlWindow)
    {
        entry.window = qmlWindow;

        const bool fixed = hasFixedSize(qmlWindow->maximumSize());
        QSize size = qmlWindow->size();
        if (size.width() <= 1 || size.height() <= 1)
        {
            size = qmlWindow->minimumSize();
        }

        // The container takes the QQuickWindow as its child window.
        QWidget* container = QWidget::createWindowContainer(qmlWindow);
        if (fixed && size.isValid() && !size.isEmpty())
        {
            container->setFixedSize(size);
        }
        else
        {
            container->setMinimumSize(qmlWindow->minimumSize());
        }

        entry.page = createPage(container, qmlWindow->title(), true, fixed);

        if (fixed)
        {
            // QML dialogs set their final size (height bound to their content) after
            // they are created: keep the container at the window's own size.
            auto followSize = [container = QPointer<QWidget>(container), qmlWindow]()
            {
                const QSize size = qmlWindow->size();
                if (container && size.width() > 1 && size.height() > 1 &&
                    container->size() != size)
                {
                    container->setFixedSize(size);
                }
            };
            connect(qmlWindow, &QWindow::widthChanged, container, followSize);
            connect(qmlWindow, &QWindow::heightChanged, container, followSize);
        }

        if (auto* quickWindow = qobject_cast<QQuickWindow*>(qmlWindow))
        {
            connect(quickWindow,
                    &QQuickWindow::colorChanged,
                    this,
                    [this, qmlWindow]()
                    {
                        const int index = indexOfDialog(qmlWindow);
                        if (index >= 0)
                        {
                            updatePageBackground(mPages.at(index));
                        }
                    });
        }

        if (auto* qmlDialog = qobject_cast<QmlDialog*>(qmlWindow))
        {
            connect(qmlDialog,
                    &QmlDialog::finished,
                    this,
                    [this, qmlWindow]()
                    {
                        const int index = indexOfDialog(qmlWindow);
                        if (index >= 0)
                        {
                            removePage(mPages.at(index).page);
                        }
                    },
                    Qt::QueuedConnection);
        }

        connect(qmlWindow,
                &QWindow::visibleChanged,
                this,
                [this, qmlWindow](bool visible)
                {
                    // Hidden by the code (not because another page went on top).
                    if (visible || mSwitching)
                    {
                        return;
                    }
                    const int index = indexOfDialog(qmlWindow);
                    if (index >= 0 && index == mPages.size() - 1)
                    {
                        removePage(mPages.at(index).page);
                    }
                });

        connect(qmlWindow,
                &QObject::destroyed,
                this,
                [this, page = entry.page]()
                {
                    removePage(page);
                });
    }
    else
    {
        const bool fixed = hasFixedSize(dialog->maximumSize());
        const QSize size = dialog->size();
        dialog->setParent(nullptr);
        dialog->setWindowFlags(Qt::Widget);
        if (fixed)
        {
            dialog->resize(size);
        }
        entry.page = createPage(dialog, dialog->windowTitle(), true, fixed);
        dialog->installEventFilter(this);
    }

    connect(dialog,
            &QObject::destroyed,
            this,
            [this, page = entry.page]()
            {
                removePage(page);
            });

    mPages.append(entry);
    mStack->addWidget(entry.page);
    updatePageBackground(entry);
    updateCurrentPage();

    if (!qmlWindow)
    {
        dialog->show();
    }
    else
    {
        qmlWindow->setVisible(true);
    }

    showHost();
}

QWidget* SingleWindowHost::createPage(QWidget* content,
                                      const QString& title,
                                      bool withHeader,
                                      bool fixedSize)
{
    auto* page = new QWidget();
    page->setObjectName(QLatin1String("SingleWindowPage"));
    page->setAttribute(Qt::WA_StyledBackground, true);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    if (withHeader)
    {
        auto* header = new QWidget(page);
        header->setObjectName(QLatin1String("SingleWindowHeader"));
        header->setAttribute(Qt::WA_StyledBackground, true);
        auto* headerLayout = new QHBoxLayout(header);
        headerLayout->setContentsMargins(16, 8, 8, 8);

        auto* titleLabel = new QLabel(title, header);
        QFont font(titleLabel->font());
        font.setBold(true);
        titleLabel->setFont(font);

        auto* closeButton = new QToolButton(header);
        closeButton->setText(QString::fromUtf8("\u2715"));
        closeButton->setAutoRaise(true);
        closeButton->setToolTip(tr("Close"));
        connect(closeButton, &QToolButton::clicked, this, &SingleWindowHost::closeTopPage);

        headerLayout->addWidget(titleLabel, 1);
        headerLayout->addWidget(closeButton);
        layout->addWidget(header);
    }

    if (fixedSize)
    {
        // Keep small dialogs at their own size, centred in the window.
        auto* center = new QWidget(page);
        center->setObjectName(QLatin1String("SingleWindowCenter"));
        center->setAttribute(Qt::WA_StyledBackground, true);
        auto* grid = new QGridLayout(center);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->addWidget(content, 0, 0, Qt::AlignCenter);
        layout->addWidget(center, 1);
    }
    else
    {
        layout->addWidget(content, 1);
    }

    return page;
}

void SingleWindowHost::removePage(QWidget* page)
{
    int index = -1;
    for (int i = 0; i < mPages.size(); ++i)
    {
        if (mPages.at(i).page == page)
        {
            index = i;
            break;
        }
    }

    if (index < 0)
    {
        return;
    }

    const Page entry = mPages.takeAt(index);
    if (entry.page)
    {
        mSwitching = true;
        mStack->removeWidget(entry.page);
        entry.page->hide();
        mSwitching = false;
    }

    if (entry.dialog)
    {
        entry.dialog->removeEventFilter(this);
    }

    // Give the dialog back its own life (DialogOpener deletes it after finished())
    // before the page, which would delete its children, goes away.
    QPointer<QWidget> pageToDelete = entry.page;
    QPointer<QWidget> dialog = entry.dialog;
    QPointer<QWindow> window = entry.window;
    const bool isQml = !entry.window.isNull();
    QTimer::singleShot(0,
                       this,
                       [pageToDelete, dialog, window, isQml]()
                       {
                           if (isQml)
                           {
                               if (window && window->parent())
                               {
                                   window->setParent(nullptr);
                               }
                           }
                           else if (dialog && pageToDelete && dialog->parent() &&
                                    dialog->window() == pageToDelete->window())
                           {
                               dialog->hide();
                               dialog->setParent(nullptr);
                           }

                           if (pageToDelete)
                           {
                               pageToDelete->deleteLater();
                           }
                       });

    updateCurrentPage();
}

void SingleWindowHost::closeTopPage()
{
    if (mPages.isEmpty() || mPages.last().isBase)
    {
        hide();
        return;
    }

    const Page& top = mPages.last();
    if (top.window)
    {
        if (auto* qmlDialog = qobject_cast<QmlDialog*>(top.window.data()))
        {
            qmlDialog->close();
        }
        else
        {
            top.window->hide();
        }
    }
    else if (top.dialog)
    {
        top.dialog->close();
    }

    // The dialog refused to close or did not hide itself: drop the page anyway.
    if (!mPages.isEmpty() && !mPages.last().isBase && mPages.last().page == top.page)
    {
        const bool stillShown = top.window ? top.window->isVisible() :
                                             (top.dialog && !top.dialog->isHidden());
        if (!stillShown)
        {
            removePage(top.page);
        }
    }
}

void SingleWindowHost::updateCurrentPage()
{
    if (mPages.isEmpty())
    {
        return;
    }

    mSwitching = true;
    const Page& top = mPages.last();
    mStack->setCurrentWidget(top.page);
    if (top.isBase && top.dialog && top.dialog->isHidden())
    {
        top.dialog->show();
    }
    mSwitching = false;

    const QString title = top.isBase ? QLatin1String("MEGA") :
                          top.window ? top.window->title() :
                          top.dialog ? top.dialog->windowTitle() :
                                       QString();
    setWindowTitle(title.isEmpty() ? QLatin1String("MEGA") : title);
}

void SingleWindowHost::showHost()
{
    if (isMinimized())
    {
        showNormal();
    }
    show();
    raise();
    activateWindow();
    if (QWindow* handle = windowHandle())
    {
        handle->requestActivate();
    }
}

void SingleWindowHost::closeEvent(QCloseEvent* event)
{
    // Closing the window only hides it: the app keeps running in the tray, and the
    // open pages are there again on the next tray click.
    event->ignore();
    hide();
}

bool SingleWindowHost::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Hide && !mSwitching)
    {
        auto* widget = qobject_cast<QWidget*>(watched);
        // isHidden(): hidden on purpose (done(), close()...), not because its page
        // left the screen.
        if (widget && widget->isHidden())
        {
            const int index = indexOfDialog(widget);
            if (index >= 0 && !mPages.at(index).isBase)
            {
                QPointer<QWidget> page = mPages.at(index).page;
                QTimer::singleShot(0,
                                   this,
                                   [this, page, widget = QPointer<QWidget>(widget)]()
                                   {
                                       // Shown again in the meantime: keep it.
                                       if (page && (!widget || widget->isHidden()))
                                       {
                                           removePage(page);
                                       }
                                   });
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}
