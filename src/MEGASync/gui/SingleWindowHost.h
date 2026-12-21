#ifndef SINGLE_WINDOW_HOST_H
#define SINGLE_WINDOW_HOST_H

#include <QList>
#include <QPointer>
#include <QWidget>

class QLabel;
class QStackedLayout;
class QWindow;

// Single-window mode (niri): instead of opening one top-level window per dialog,
// every dialog shown through DialogOpener becomes a page of this window. The tray
// panel (InfoDialog) is the base page; the other dialogs are stacked on top of it
// and only the most recent one is visible. Closing a page shows the one below.
//
// Enabled on niri (NIRI_SOCKET set) unless MEGASYNC_SINGLE_WINDOW=0; it can be
// forced elsewhere with MEGASYNC_SINGLE_WINDOW=1.
class SingleWindowHost: public QWidget
{
    Q_OBJECT

public:
    static bool isEnabled();
    static SingleWindowHost* instance();

    // The tray panel, always at the bottom of the stack.
    void setBasePage(QWidget* widget);
    QWidget* basePage() const;
    bool isBasePageCurrent() const;

    // Embeds a dialog as the top page and shows the host window. For a QML dialog,
    // dialog is its wrapper (never shown itself) and qmlWindow the visible
    // QQuickWindow; QWidget::windowHandle() is not virtual, so the caller, which
    // knows the wrapper type, has to pass it.
    void present(QWidget* dialog, QWindow* qmlWindow = nullptr);
    bool contains(const QWidget* dialog) const;

    // Shows the host window, raised and activated.
    void showHost();

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Page
    {
        QPointer<QWidget> page; // container added to the stack
        QPointer<QWidget> dialog; // embedded widget dialog or QML wrapper
        QPointer<QWindow> window; // inner QQuickWindow of a QML dialog
        bool isBase = false;
    };

    explicit SingleWindowHost(QWidget* parent = nullptr);

    void applyTheme();
    void updatePageBackground(const Page& entry);
    QWidget* createPage(QWidget* content, const QString& title, bool withHeader, bool fixedSize);
    void removePage(QWidget* page);
    void closeTopPage();
    void updateCurrentPage();
    int indexOfDialog(const QObject* dialogOrWindow) const;

    QStackedLayout* mStack;
    QList<Page> mPages;
    bool mSwitching = false;
};

#endif // SINGLE_WINDOW_HOST_H
